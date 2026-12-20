// Kanal efektleri: EQ, gürültü kapısı, kompresör, sınırlayıcı. Platformdan bağımsız, stereo float.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

inline float dbToLin(float db) { return db <= -60.f ? 0.f : std::pow(10.f, db / 20.f); }
inline float smoothCoef(float ms, float rate) { return 1.f - std::exp(-1000.f / (ms * rate)); }

// Tek bir EQ bandı (RBJ). Kazanç blok blok yumuşatılır, böylece düğme çevirince cızırtı olmaz.
class Band {
public:
    enum Type { LowShelf, Peak, HighShelf };
    Band(Type t, float hz, float rate) : type(t), f(std::min(hz, rate * 0.4f)), fs(rate) {}
    void process(float* x, int n, float db) {
        cur += (db - cur) * std::min(1.f, n / (fs * 0.03f));
        if (std::fabs(cur - db) < 0.02f) cur = db;
        if (cur == 0 && made == 0) { z[0] = z[1] = z[2] = z[3] = 0; return; }
        if (cur != made) design();
        for (int i = 0; i < n; i++) for (int c = 0; c < 2; c++) {
            double in = x[i * 2 + c], y = b0 * in + z[c * 2];
            z[c * 2] = b1 * in - a1 * y + z[c * 2 + 1] + 1e-20; z[c * 2 + 1] = b2 * in - a2 * y;
            x[i * 2 + c] = (float)y;
        }
    }
private:
    void design() {
        made = cur;
        double A = std::pow(10.0, cur / 40.0), w = 2 * 3.14159265358979 * f / fs, c = std::cos(w), s = std::sin(w), a0;
        if (type == Peak) {
            double al = s / (2 * 0.8); a0 = 1 + al / A;
            b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a1 = -2 * c; a2 = 1 - al / A;
        } else {
            double k = 2 * std::sqrt(A) * (s / 2 * std::sqrt(2.0)), g = type == LowShelf ? 1 : -1;
            a0 = (A + 1) + g * (A - 1) * c + k;
            b0 = A * ((A + 1) - g * (A - 1) * c + k); b1 = g * 2 * A * ((A - 1) - g * (A + 1) * c); b2 = A * ((A + 1) - g * (A - 1) * c - k);
            a1 = g * -2 * ((A - 1) + g * (A + 1) * c); a2 = (A + 1) + g * (A - 1) * c - k;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }
    Type type; float f, fs, cur = 0, made = 0;
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z[4] = {0, 0, 0, 0};
};

// Gürültü kapısı: amount 0 kapalı, 10 en sert
class Gate {
public:
    explicit Gate(float rate) : fs(rate), env(0), gain(1), hold(0) {}
    void process(float* x, int n, float amount) {
        if (amount <= 0.05f && gain > 0.999f) { gain = 1; return; }
        float open = amount <= 0.05f ? 0.f : dbToLin(-58.f + amount * 3.8f), close = open * 0.6f;
        float rel = smoothCoef(15, fs), up = smoothCoef(2, fs), down = smoothCoef(90, fs);
        for (int i = 0; i < n; i++) {
            float p = std::max(std::fabs(x[i * 2]), std::fabs(x[i * 2 + 1]));
            env = p > env ? p : env + (p - env) * rel;
            if (env >= open) { hold = (int)(fs * 0.15f); on = true; } else if (env < close && hold > 0) hold--; else if (env < close) on = false;
            gain += ((on ? 1.f : 0.f) - gain) * (on ? up : down);
            x[i * 2] *= gain; x[i * 2 + 1] *= gain;
        }
    }
private:
    float fs, env, gain; int hold; bool on = true;
};

// Tek düğmeli kompresör: amount arttıkça eşik düşer, oran artar, kayıp seviye geri eklenir
class Compressor {
public:
    explicit Compressor(float rate) : fs(rate) {}
    void process(float* x, int n, float amount) {
        if (amount <= 0.05f) { red = 0; return; }
        float thr = -8.f - amount * 2.2f, slope = 1.f - 1.f / (1.5f + amount * 0.4f), makeup = -thr * slope * 0.45f;
        float at = smoothCoef(6, fs), re = smoothCoef(140, fs);
        for (int i = 0; i < n; i++) {
            float p = std::max(std::fabs(x[i * 2]), std::fabs(x[i * 2 + 1])) + 1e-9f, over = 20.f * std::log10(p) - thr;
            float want = over <= -3 ? 0.f : over >= 3 ? over * slope : slope * (over + 3) * (over + 3) / 12.f; // yumuşak diz
            red += (want - red) * (want > red ? at : re);
            float g = std::pow(10.f, (makeup - red) / 20.f);
            x[i * 2] *= g; x[i * 2 + 1] *= g;
        }
    }
private:
    float fs, red = 0;
};

// 2 ms ileri bakışlı sınırlayıcı: çıkış hiçbir zaman tavanı aşmaz
class Limiter {
public:
    explicit Limiter(float rate) : L(std::max(8, (int)(rate * 0.002f))), buf(L * 2), need(L + 1, 1.f), box(L, 1.f), rel(smoothCoef(120, rate)), sum(L) {}
    void process(float* x, int n) {
        const float ceiling = 0.966f; // -0,3 dB
        for (int i = 0; i < n; i++) {
            float p = std::max(std::fabs(x[i * 2]), std::fabs(x[i * 2 + 1]));
            need[ni] = p > ceiling ? ceiling / p : 1.f; ni = (ni + 1) % (L + 1);
            if (need[(ni + L) % (L + 1)] < 1.f || env < 1.f) { float m = 1.f; for (float v : need) m = std::min(m, v); env = m < env ? m : std::min(m, env + (1.0001f - env) * rel); }
            sum += env - box[bi]; box[bi] = env;
            float g = std::min(1.0, sum / L), l = buf[bi * 2], r = buf[bi * 2 + 1];
            buf[bi * 2] = x[i * 2]; buf[bi * 2 + 1] = x[i * 2 + 1]; if (++bi == L) { bi = 0; sum = 0; for (float v : box) sum += v; }
            x[i * 2] = std::max(-ceiling, std::min(ceiling, l * g)); x[i * 2 + 1] = std::max(-ceiling, std::min(ceiling, r * g));
        }
    }
private:
    int L; std::vector<float> buf, need, box; float rel, env = 1; double sum; int ni = 0, bi = 0;
};
