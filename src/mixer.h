// Mikserin ayarları ve karıştırma çekirdeği (Windows'a bağlı değildir, testlerde de kullanılır)
#pragma once
#include <atomic>
#include <memory>
#include "effects.h"
#include "resampler.h"

enum { MIC, AUX, PC, STRIPS };          // girişler
enum { BUSES = 4, REC = 4, ROUTES = 5 }; // A1..A4 ve kayıt

struct StripParams {
    std::atomic<float> gain{0}, bass{0}, mid{0}, treble{0}, gate{0}, comp{0}, pan{0}, duck{0};
    std::atomic<bool> route[ROUTES]; std::atomic<bool> mute{false}, solo{false}, mono{false};
    StripParams() { for (auto& r : route) r = false; }
};
struct BusParams { std::atomic<float> gain{0}, bass{0}, treble{0}, delay{0}; std::atomic<bool> mute{false}, mono{false}; };
struct Params {
    StripParams strip[STRIPS]; BusParams bus[BUSES];
    std::atomic<int> syncMask{-1};  // eşitleme: -1 kapalı, değilse yalnızca bit'i açık çıkışlar yalnızca bilgisayar sesini çalar
    std::atomic<float> system{0};   // tam denetimde Windows ses düzeyi (dB); ses tuşları çalışmaya devam etsin diye
};

struct Source { // bir girişin yakalanan sesi
    Ring ring; std::atomic<int> rate{0}; std::atomic<uint32_t> epoch{0}; // epoch: kaynak yeniden açıldı
    std::atomic<float> peak[2]; Source() { peak[0] = peak[1] = 0; }
};
inline void holdPeak(std::atomic<float>& a, float v) { if (v > a.load()) a = v; }

// Bir çıkış için bütün girişleri örnekleme hızına çevirir, işler ve toplar
class BusMixer {
    struct Strip {
        std::unique_ptr<Reader> rd; uint32_t epoch = ~0u; Gate gate; Band lo, mid, hi; Compressor comp; float gl = 0, gr = 0;
        explicit Strip(float r) : gate(r), lo(Band::LowShelf, 140, r), mid(Band::Peak, 1200, r), hi(Band::HighShelf, 7000, r), comp(r) {}
    };
    int route; float fs; double chunkMs; std::vector<Strip> st; Band lo, hi; Limiter lim; float g = 0, duck = 1; std::vector<float> t;
public:
    BusMixer(int routeIdx, float rate, double chunk) : route(routeIdx), fs(rate), chunkMs(chunk), lo(Band::LowShelf, 140, rate), hi(Band::HighShelf, 7000, rate), lim(rate) { for (int i = 0; i < STRIPS; i++) st.emplace_back(rate); }
    uint64_t drops() const { uint64_t n = 0; for (auto& s : st) if (s.rd) n += s.rd->underruns; return n; }
    // skipPc: bu çıkış bilgisayar sesini zaten Windows'tan doğrudan alıyor
    void process(Params& P, Source* src, float* out, int n, int64_t now) {
        std::fill(out, out + n * 2, 0.f); t.resize((size_t)n * 2);
        bool solo = false; for (auto& s : P.strip) solo |= s.solo;
        BusParams* B = route < BUSES ? &P.bus[route] : nullptr; float duckAmt = P.strip[PC].duck, micPeak = 0; const int sync = P.syncMask;
        for (int i = 0; i < STRIPS; i++) {
            Strip& s = st[i]; StripParams& p = P.strip[i]; int rate = src[i].rate; uint32_t ep = src[i].epoch;
            if (!rate) { s.rd.reset(); s.gl = s.gr = 0; continue; }
            if (!s.rd || s.epoch != ep) { s.rd.reset(new Reader(rate, fs, chunkMs)); s.epoch = ep; }
            bool audible = sync >= 0 ? i == PC && (sync >> route & 1) : p.route[route] && !p.mute && (!solo || p.solo), side = sync < 0 && i == MIC && duckAmt > 0.05f && !p.mute;
            if (!audible && !side && s.gl + s.gr < 1e-5f) { s.gl = s.gr = 0; s.rd->rest(); continue; }
            s.rd->process(src[i].ring, t.data(), n, B ? B->delay.load() : 0.f, now);
            if (sync < 0) {
                if (p.mono) for (int k = 0; k < n; k++) t[k*2] = t[k*2+1] = (t[k*2] + t[k*2+1]) * .5f;
                s.gate.process(t.data(), n, p.gate); s.lo.process(t.data(), n, p.bass); s.mid.process(t.data(), n, p.mid); s.hi.process(t.data(), n, p.treble); s.comp.process(t.data(), n, p.comp);
            }
            if (side) for (int k = 0; k < n * 2; k++) micPeak = std::max(micPeak, std::fabs(t[k]));
            float a = !audible ? 0.f : sync >= 0 ? 1.f : dbToLin(p.gain), pan = sync >= 0 ? 0.f : p.pan.load();
            if (i == PC && B) a *= dbToLin(P.system);
            float L = a * std::min(1.f, 1.f - pan), R = a * std::min(1.f, 1.f + pan), d0 = 1, d1 = 1;
            if (i == PC) { // mikrofonda konuşma varken kısılır
                float want = micPeak > 0.02f ? dbToLin(-duckAmt) : 1.f; d0 = duck; duck += (want - duck) * std::min(1.f, n / (fs * (want < duck ? 0.04f : 0.6f))); d1 = duck;
            }
            for (int k = 0; k < n; k++) { float m = (k + 1.f) / n, d = d0 + (d1 - d0) * m; out[k*2] += t[k*2] * (s.gl + (L - s.gl) * m) * d; out[k*2+1] += t[k*2+1] * (s.gr + (R - s.gr) * m) * d; }
            s.gl = L; s.gr = R;
        }
        float a = 1;
        if (B) { a = B->mute && sync < 0 ? 0.f : dbToLin(B->gain); lo.process(out, n, B->bass); hi.process(out, n, B->treble); if (B->mono) for (int k = 0; k < n; k++) out[k*2] = out[k*2+1] = (out[k*2] + out[k*2+1]) * .5f; }
        for (int k = 0; k < n; k++) { float m = g + (a - g) * (k + 1.f) / n; out[k*2] *= m; out[k*2+1] *= m; } g = a;
        lim.process(out, n);
    }
};
