// Ses halkası ve uyarlanabilir yeniden örnekleyici (saat kaymasını da düzeltir)
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>
#include <xmmintrin.h>

struct Ring { // tek yazar, çok okur; stereo float
    static const uint32_t CAP = 1u << 18, MASK = CAP - 1;
    std::vector<float> d = std::vector<float>((size_t)CAP * 2, 0.f);
    std::atomic<uint64_t> w{0};
    std::atomic<int64_t> wTimeNs{0}; // son yazma anı
    void write(const float* s, uint32_t n, int64_t now) {
        uint64_t p = w.load(std::memory_order_relaxed);
        for (uint32_t i = 0; i < n; i++) {
            size_t k = (size_t)((p + i) & MASK) * 2;
            d[k] = s ? s[i * 2] : 0.f; d[k + 1] = s ? s[i * 2 + 1] : 0.f;
        }
        wTimeNs.store(now, std::memory_order_relaxed);
        w.store(p + n, std::memory_order_release);
    }
};

class Reader {
    static const int PH = 256;
    int taps = 64, half = 32;
    std::vector<float> tab;
    double srcRate, dstRate, pos = 0, avgLag = 0;
    bool playing = false, started = false; // started: pos gecerli (kopma sonrasi geri sarmamak icin)
    double baseMs = 40, floorMs = 40, cleanSec = 0, holdSec = 20, lastDelay = 0; bool eased = false; double settle = 0, lagSum = 0, lagCount = 0; // takılma payı: artar, ses temiz kalınca yavaşça iner
    std::vector<float> tmp; float wrap[512];
    static double i0(double x) { double s = 1, t = 1; for (int k = 1; k < 40; k++) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; }
    void build() {
        double r = std::max(1.0, srcRate / dstRate);
        taps = std::min(256, (int)std::ceil(64 * r / 4) * 4); half = taps / 2;
        double fc = std::min(1.0, dstRate / srcRate), beta = 9.0, ib = i0(beta);
        tab.assign((size_t)(PH + 1) * taps, 0.f);
        for (int p = 0; p <= PH; p++) {
            double fr = (double)p / PH, sum = 0; std::vector<double> c(taps);
            for (int i = 0; i < taps; i++) {
                double x = (i - (half - 1)) - fr, u = x / half;
                double win = std::fabs(u) >= 1 ? 0 : i0(beta * std::sqrt(1 - u * u)) / ib;
                double a = M_PI * x * fc;
                c[i] = win * (std::fabs(a) < 1e-9 ? 1 : std::sin(a) / a); sum += c[i];
            }
            for (int i = 0; i < taps; i++) tab[(size_t)p * taps + i] = (float)(c[i] / sum);
        }
    }
    void render(const Ring& R, double& at, double step, float* out, int n) {
        for (int k = 0; k < n; k++) {
            int64_t ip = (int64_t)std::floor(at); double f = (at - ip) * PH; int p = (int)f; float m = (float)(f - p);
            const float *a = &tab[(size_t)p * taps], *b = a + taps;
            const uint64_t first = (uint64_t)(ip - half + 1); size_t q = (size_t)(first & Ring::MASK);
            const float* s = &R.d[q * 2];
            if (q + taps > Ring::CAP) { for (int i = 0; i < taps; i++) { size_t z = (size_t)((first + i) & Ring::MASK) * 2; wrap[i * 2] = R.d[z]; wrap[i * 2 + 1] = R.d[z + 1]; } s = wrap; }
            __m128 acc = _mm_setzero_ps(), mm = _mm_set1_ps(m);
            for (int i = 0; i < taps; i += 4) {
                __m128 c = _mm_loadu_ps(a + i); c = _mm_add_ps(c, _mm_mul_ps(mm, _mm_sub_ps(_mm_loadu_ps(b + i), c)));
                acc = _mm_add_ps(acc, _mm_mul_ps(_mm_unpacklo_ps(c, c), _mm_loadu_ps(s + i * 2)));
                acc = _mm_add_ps(acc, _mm_mul_ps(_mm_unpackhi_ps(c, c), _mm_loadu_ps(s + i * 2 + 4)));
            }
            float v[4]; _mm_storeu_ps(v, acc); float l = v[0] + v[2], r = v[1] + v[3];
            out[k * 2] = l; out[k * 2 + 1] = r; at += step;
        }
    }
    void crossTo(const Ring& R, double np, double ratio, float* out, int n) { // eski yerden yeni yere bir blokta geçer
        tmp.resize((size_t)n * 2); render(R, pos, ratio, tmp.data(), n); pos = np; render(R, pos, ratio, out, n);
        for (int i = 0; i < n; i++) { float g = (i + 1.f) / n; out[i*2] = out[i*2]*g + tmp[i*2]*(1-g); out[i*2+1] = out[i*2+1]*g + tmp[i*2+1]*(1-g); }
    }
public:
    uint64_t underruns = 0, jumps = 0; double corr = 0, lagMs = 0;
    Reader(double src, double dst, double chunkMs) : srcRate(src), dstRate(dst) { baseMs = floorMs = std::max(40.0, chunkMs + 30.0); build(); }
    void rest() { playing = started = false; } // kanal duyulmuyor: hesabı bırak, dönünce yumuşak başla
    // n kare stereo üretir; delayMs kullanıcının eklediği gecikme
    void process(const Ring& R, float* out, int n, double delayMs, int64_t now) {
        uint64_t w = R.w.load(std::memory_order_acquire);
        double el = (now - R.wTimeNs.load(std::memory_order_relaxed)) * 1e-9;
        double wEst = (double)w + std::min(std::max(el, 0.0), 0.012) * srcRate;
        if (playing) {
            cleanSec += n / dstRate;
            if (baseMs > floorMs && cleanSec > holdSec) { baseMs = std::max(floorMs, baseMs - 0.5 * n / dstRate); eased = true; } // saniyede 0,5 ms: duyulmaz
        }
        double shift = (delayMs - lastDelay) * 1e-3 * srcRate; lastDelay = delayMs;
        double target = (baseMs + delayMs) * 1e-3 * srcRate + half, ratio = srcRate / dstRate;
        if (!playing) {
            if ((double)w < target + half) { memset(out, 0, sizeof(float) * 2 * n); return; }
            double np = wEst - target;
            if (el > 0.06 || (started && np < pos)) { memset(out, 0, sizeof(float) * 2 * n); return; } // kaynak durmus ya da tampon henuz dolmadi
            pos = np; avgLag = target; playing = started = true; corr = 0; settle = 2; lagSum = lagCount = 0;
            if (pos + n * ratio + half + 2 > (double)w) { playing = false; memset(out, 0, sizeof(float) * 2 * n); return; }
            render(R, pos, ratio, out, n);
            int f = std::min(n, 240); for (int i = 0; i < f; i++) { out[i * 2] *= (float)i / f; out[i * 2 + 1] *= (float)i / f; }
            return;
        }
        if (std::fabs(shift) > 0.5) { // kullanıcı gecikmeyi değiştirdi: saat düzeltmesini bekleme, yumuşak geçişle hemen kay
            double np = pos - shift;
            if (np > half && wEst - np < Ring::CAP - 8192 && std::max(np, pos) + n * ratio + half + 2 <= (double)w) { crossTo(R, np, ratio, out, n); avgLag += shift; lagSum = lagCount = 0; if (settle > 0) settle = 2; return; }
        }
        double lag = wEst - pos;
        if (lag > target + 0.06 * srcRate || lag < target - 0.025 * srcRate) {
            double np = wEst - target;
            if (np > half && np + n * ratio + half + 2 <= (double)w && pos + n * ratio + half + 2 <= (double)w && lag < Ring::CAP - 8192) {
                crossTo(R, np, ratio, out, n);
                avgLag = target; corr = 0; jumps++; return;
            }
            if (lag >= Ring::CAP - 8192) { playing = false; memset(out, 0, sizeof(float) * 2 * n); return; }
        }
        if (settle > 0) { // ilk konum tek bir ana bakılarak seçildi: 2 sn ortalamasıyla bir kez düzelt, çıkışlar birbirine otursun
            lagSum += lag - target; lagCount++; settle -= n / dstRate;
            if (settle <= 0) { double off = lagSum / lagCount, np = pos + off; if (std::fabs(off) > srcRate * 0.0003 && np > half && std::max(np, pos) + n * ratio + half + 2 <= (double)w) { crossTo(R, np, ratio, out, n); avgLag = target; corr = 0; return; } }
            avgLag = target; corr = 0; if (pos + n * ratio + half + 2 <= (double)w) { render(R, pos, ratio, out, n); return; }
        }
        avgLag += (lag - avgLag) * std::min(1.0, n / dstRate / 1.0);
        corr = std::max(-0.002, std::min(0.002, (avgLag - target) / srcRate * 0.08));
        lagMs = avgLag / srcRate * 1000;
        double step = ratio * (1 + corr);
        int can = (int)std::floor(((double)w - half - 2 - pos) / step);
        if (can >= n) { render(R, pos, step, out, n); return; }
        can = std::max(0, can); render(R, pos, step, out, can); // veri bitti: yumuşak kapat, yeniden doldur
        int f = std::min(can, 240); for (int i = 0; i < f; i++) { float g = (float)i / f; int k = can - 1 - i; out[k*2] *= g; out[k*2+1] *= g; }
        memset(out + can * 2, 0, sizeof(float) * 2 * (n - can));
        underruns++; baseMs = std::min(120.0, baseMs + 8); playing = false; cleanSec = 0;
        if (eased) { holdSec = std::min(1800.0, holdSec * 3); eased = false; } // inince yine takıldı: bu cihaz paya ihtiyaç duyuyor, bir sonraki inişi geciktir
    }
};
