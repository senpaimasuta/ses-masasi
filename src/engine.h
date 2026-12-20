// WASAPI motoru: her giriş ve çıkış kendi iş parçacığında çalışır, hata olursa kendini yeniden kurar
#pragma once
#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include "mixer.h"
#include "apps.h"

template <class T> struct Com {
    T* p = nullptr;
    Com() {}
    ~Com() { reset(); }
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    void reset() { if (p) { p->Release(); p = nullptr; } }
    T* operator->() { return p; }
    T** operator&() { reset(); return &p; }
    explicit operator bool() const { return p != nullptr; }
};

inline int64_t nowNs() {
    static const double freq = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return (double)x.QuadPart; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c); return (int64_t)(c.QuadPart / freq * 1e9);
}

// Windows karışım biçimi <-> stereo float
struct Format {
    int ch = 2, rate = 48000, bits = 32, align = 8; bool flt = true; DWORD mask = 0;
    bool set(const WAVEFORMATEX* w) {
        ch = w->nChannels; rate = w->nSamplesPerSec; bits = w->wBitsPerSample; align = w->nBlockAlign; flt = w->wFormatTag == WAVE_FORMAT_IEEE_FLOAT; mask = 0;
        if (w->wFormatTag == WAVE_FORMAT_EXTENSIBLE) { auto e = (const WAVEFORMATEXTENSIBLE*)w; flt = e->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT; mask = e->dwChannelMask; }
        return ch > 0 && rate > 0 && align == ch * bits / 8 && (flt ? bits == 32 : (bits == 16 || bits == 24 || bits == 32));
    }
    float get(const BYTE* p) const {
        if (flt) return *(const float*)p;
        if (bits == 16) return *(const int16_t*)p / 32768.f;
        if (bits == 24) return (float)((int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) / 2147483648.0);
        return (float)(*(const int32_t*)p / 2147483648.0);
    }
    void put(BYTE* p, float v) const {
        if (flt) { *(float*)p = v; return; }
        double c = v > 1 ? 1 : v < -1 ? -1 : v;
        if (bits == 16) *(int16_t*)p = (int16_t)lrint(c * 32767);
        else if (bits == 24) { int32_t x = (int32_t)lrint(c * 8388607); p[0] = (BYTE)x; p[1] = (BYTE)(x >> 8); p[2] = (BYTE)(x >> 16); }
        else *(int32_t*)p = (int32_t)(c * 2147483647.0);
    }
    void toStereo(const BYTE* p, uint32_t n, float* o) const {
        int B = bits / 8; DWORD m = mask ? mask : (ch == 8 ? 0x63F : ch == 6 ? 0x3F : ch == 4 ? 0x33 : 0x3);
        for (uint32_t i = 0; i < n; i++, p += align) {
            float L = get(p), R = ch > 1 ? get(p + B) : L;
            for (int b = 0, c = 0; ch > 2 && b < 32 && c < ch; b++) if (m >> b & 1) { // merkez ve arka kanalları stereoya indir
                float v = c > 1 ? get(p + c * B) * 0.7071f : 0;
                if (b == 2) { L += v; R += v; } else if (b == 4 || b == 9) L += v; else if (b == 5 || b == 10) R += v;
                c++;
            }
            o[i * 2] = L; o[i * 2 + 1] = R;
        }
    }
    void fromStereo(const float* s, uint32_t n, BYTE* p) const {
        int B = bits / 8; memset(p, 0, (size_t)n * align);
        for (uint32_t i = 0; i < n; i++, p += align) { if (ch == 1) put(p, (s[i * 2] + s[i * 2 + 1]) * .5f); else { put(p, s[i * 2]); put(p + B, s[i * 2 + 1]); } }
    }
};

class RenderStream {
public:
    Com<IMMDeviceEnumerator> en; Com<IMMDevice> dev; Com<IAudioClient> client; Com<IAudioRenderClient> render;
    Format f; HANDLE ev = nullptr; UINT32 buf = 0, fill = 0; double periodMs = 10;
    ~RenderStream() { if (client) client->Stop(); render.reset(); client.reset(); if (ev) CloseHandle(ev); }
    HRESULT open(const std::wstring& id) {
        HRESULT h = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en);
        if (SUCCEEDED(h)) h = en->GetDevice(id.c_str(), &dev);
        if (SUCCEEDED(h)) h = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client);
        WAVEFORMATEX* w = nullptr; if (SUCCEEDED(h)) h = client->GetMixFormat(&w);
        if (FAILED(h)) return h;
        h = f.set(w) ? client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_NOPERSIST, 400000, 0, w, nullptr) : AUDCLNT_E_UNSUPPORTED_FORMAT;
        CoTaskMemFree(w); if (FAILED(h)) return h;
        ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (FAILED(h = client->SetEventHandle(ev)) || FAILED(h = client->GetBufferSize(&buf)) || FAILED(h = client->GetService(__uuidof(IAudioRenderClient), (void**)&render))) return h;
        REFERENCE_TIME per = 100000; client->GetDevicePeriod(&per, nullptr); periodMs = per / 10000.0;
        fill = std::min<UINT32>(buf, (UINT32)(std::max(20.0, 2 * periodMs) * f.rate / 1000));
        BYTE* p; if (SUCCEEDED(render->GetBuffer(fill, &p))) render->ReleaseBuffer(fill, AUDCLNT_BUFFERFLAGS_SILENT);
        return S_OK;
    }
    HRESULT room(UINT32& n) { UINT32 pad = 0; HRESULT h = client->GetCurrentPadding(&pad); n = pad < fill ? fill - pad : 0; return h; }
};

struct ThreadScope { // COM + gerçek zamanlı öncelik
    DWORD t = 0; HANDLE h;
    ThreadScope() { CoInitializeEx(nullptr, COINIT_MULTITHREADED); h = AvSetMmThreadCharacteristicsW(L"Pro Audio", &t); }
    ~ThreadScope() { if (h) AvRevertMmThreadCharacteristics(h); CoUninitialize(); }
};

enum class State { Off, Opening, Live, Failed };

class Node { // tek bir cihazı yöneten iş parçacığı
public:
    std::atomic<State> state{State::Off}; std::atomic<HRESULT> error{S_OK}; std::atomic<uint64_t> drops{0};
    virtual ~Node() { if (ev) CloseHandle(ev); }
    void launch() { ev = CreateEventW(nullptr, FALSE, FALSE, nullptr); th = std::thread([this] { loop(); }); }
    void set(const std::wstring& d) { { std::lock_guard<std::mutex> g(m); if (id == d) return; id = d; } restart(); }
    void restart() { gen++; SetEvent(ev); }
    void wake() { SetEvent(ev); }
    void quit() { if (!th.joinable()) return; stop = true; restart(); th.join(); }
protected:
    virtual HRESULT run(const std::wstring& dev, uint32_t g) = 0;
    bool alive(uint32_t g) const { return gen == g; }
    HANDLE ev = nullptr;
private:
    void loop() {
        ThreadScope scope;
        while (!stop) {
            uint32_t g = gen; std::wstring d; { std::lock_guard<std::mutex> l(m); d = id; }
            if (d.empty()) { state = State::Off; if (alive(g)) WaitForSingleObject(ev, INFINITE); continue; }
            if (state != State::Failed) state = State::Opening;
            HRESULT h = run(d, g); error = h;
            if (!alive(g)) { state = State::Opening; continue; }
            state = State::Failed; WaitForSingleObject(ev, 2000); // cihaz dönene kadar 2 saniyede bir dene
        }
    }
    std::thread th; std::mutex m; std::wstring id; std::atomic<uint32_t> gen{0}; std::atomic<bool> stop{false};
};

class InputNode : public Node {
public:
    enum Probe { Idle, Asked, Passed, Broken };
    std::atomic<bool> click{false}; // eşitleme: saniyede bir "tık", bilgisayar sesiyle aynı yoldan geçer
    std::atomic<int> probe{Idle};   // aygıtın sesi geçirip geçirmediğini duyulmaz bir sesle sınar
    InputNode(Source& s, bool loop) : src(s), loopback(loop) {}
protected:
    HRESULT run(const std::wstring& dev, uint32_t g) override { HRESULT h = capture(dev, g); src.rate = 0; return h; }
private:
    static void clickTone(float* o, UINT32 n, double rate, uint64_t& at) {
        for (UINT32 i = 0; i < n; i++, at++) { double t = (at % (uint64_t)rate) / rate; o[i*2] = o[i*2+1] = t < 0.012 ? (float)(0.4 * std::sin(6.283185307 * 1800 * t) * std::exp(-t / 0.0025)) : 0.f; }
    }
    static void probeTone(float* o, UINT32 n, double rate, uint64_t& at) { // -50 dB, 15 kHz
        double hz = std::min(15000.0, rate * 0.3); for (UINT32 i = 0; i < n; i++, at++) o[i*2] = o[i*2+1] = (float)(0.00316 * std::sin(6.283185307 * hz * (at % (uint64_t)rate) / rate));
    }
    HRESULT capture(const std::wstring& dev, uint32_t g) {
        Com<IMMDeviceEnumerator> en; Com<IMMDevice> d; Com<IAudioClient> cl; Com<IAudioCaptureClient> cap; WAVEFORMATEX* w = nullptr; Format f; RenderStream quiet; HRESULT h;
        if (loopback && FAILED(h = quiet.open(dev))) return h; // sessiz akış: hiçbir şey çalmazken de yakalama aksın
        if (FAILED(h = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en))) return h;
        DWORD flags = AUDCLNT_STREAMFLAGS_NOPERSIST | (loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0);
#ifdef WINE_TEST // Wine loopback desteklemez; testte varsayılan giriş (sanal kartın monitörü) okunur
        if (loopback) { flags = AUDCLNT_STREAMFLAGS_NOPERSIST; h = en->GetDefaultAudioEndpoint(eCapture, eConsole, &d); } else
#endif
        h = en->GetDevice(dev.c_str(), &d);
        if (FAILED(h) || FAILED(h = d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&cl)) || FAILED(h = cl->GetMixFormat(&w))) return h;
        h = f.set(w) ? cl->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2000000, 0, w, nullptr) : AUDCLNT_E_UNSUPPORTED_FORMAT; CoTaskMemFree(w);
        if (FAILED(h) || FAILED(h = cl->GetService(__uuidof(IAudioCaptureClient), (void**)&cap)) || FAILED(h = cl->Start()) || (loopback && FAILED(h = quiet.client->Start()))) return h;
        src.epoch++; src.rate = f.rate; state = State::Live; std::vector<float> t; uint64_t clickAt = 0, probeAt = 0; int64_t probeEnd = 0;
        while (alive(g)) {
            WaitForSingleObject(loopback ? quiet.ev : ev, 4); // ev: ayar değişirse hemen uyan
            if (loopback) {
                if (probe == Asked) { if (!probeEnd) { probeEnd = nowNs() + 2000000000LL; probeAt = 0; } else if (nowNs() > probeEnd) { probe = Broken; probeEnd = 0; } }
                UINT32 n; if (FAILED(h = quiet.room(n))) return h;
                if (n) {
                    BYTE* p; if (FAILED(h = quiet.render->GetBuffer(n, &p))) return h; DWORD fl = AUDCLNT_BUFFERFLAGS_SILENT;
                    if (click || probe == Asked) { t.resize((size_t)n * 2); if (click) clickTone(t.data(), n, quiet.f.rate, clickAt); else probeTone(t.data(), n, quiet.f.rate, probeAt); quiet.f.fromStereo(t.data(), n, p); fl = 0; }
                    if (!click) clickAt = 0;
                    quiet.render->ReleaseBuffer(n, fl);
                }
            }
            UINT32 k = 0;
            while (SUCCEEDED(h = cap->GetNextPacketSize(&k)) && k) {
                BYTE* p; DWORD fl; h = cap->GetBuffer(&p, &k, &fl, nullptr, nullptr); if (FAILED(h)) return h; if (h == AUDCLNT_S_BUFFER_EMPTY) break;
                if (fl & AUDCLNT_BUFFERFLAGS_SILENT) src.ring.write(nullptr, k, nowNs());
                else { t.resize((size_t)k * 2); f.toStereo(p, k, t.data()); src.ring.write(t.data(), k, nowNs()); float pk[2] = {0, 0}; for (UINT32 i = 0; i < k * 2; i++) pk[i & 1] = std::max(pk[i & 1], std::fabs(t[i])); if (probe == Asked && probeEnd && std::max(pk[0], pk[1]) > 3e-4f) { probe = Passed; probeEnd = 0; } holdPeak(src, pk); }
                cap->ReleaseBuffer(k);
            }
            if (FAILED(h)) return h;
        }
        return S_OK;
    }
    Source& src; bool loopback;
};

// Bir grup sürecin sesini yakalayıp tek kaynakta toplar (Windows 10 2004 ve sonrası). Süreç listesi akış kesilmeden değişir.
class ProcessNode : public Node {
public:
    std::atomic<bool> ready{false}; // istenen bütün süreçler yakalanıyor
    ProcessNode(Source& s) : src(s) {}
    void follow(const std::vector<unsigned>& v) {
        { std::lock_guard<std::mutex> g(lm); if (v == list) return; list = v; version++; ready = false; } Node::set(v.empty() ? L"" : L"grup"); wake();
    }
protected:
    HRESULT run(const std::wstring&, uint32_t g) override { HRESULT h = gather(g); src.rate = 0; ready = false; return h; }
private:
    struct Tap { // tek bir sürecin yakalaması; açılış Windows tarafında ayrı bir iş parçacığında tamamlanır
        struct Done : IActivateAudioInterfaceCompletionHandler, IAgileObject {
            struct { int type; DWORD pid; int mode; } what; // AUDIOCLIENT_ACTIVATION_PARAMS; açılış bitene dek yaşamalı
            std::atomic<ULONG> refs{1}; HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            virtual ~Done() { CloseHandle(ev); }
            ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
            ULONG STDMETHODCALLTYPE Release() override { ULONG r = --refs; if (!r) delete this; return r; }
            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID i, void** p) override {
                if (i == __uuidof(IUnknown) || i == __uuidof(IActivateAudioInterfaceCompletionHandler)) *p = static_cast<IActivateAudioInterfaceCompletionHandler*>(this); else if (i == __uuidof(IAgileObject)) *p = static_cast<IAgileObject*>(this); else { *p = nullptr; return E_NOINTERFACE; } AddRef(); return S_OK; }
            HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override { SetEvent(ev); return S_OK; }
        };
        unsigned pid = 0; Done* done = nullptr; Com<IActivateAudioInterfaceAsyncOperation> op; Com<IAudioClient> client; Com<IAudioCaptureClient> cap; HRESULT error = S_OK; bool live = false; int64_t born = nowNs(), retryAt = 0;
#ifdef WINE_TEST // Wine süreç yakalamayı desteklemez: her süreç, numarası kadar Hz'lik bir ses çalar
        int64_t at = 0; uint64_t ph = 0;
#endif
        ~Tap() { if (client) client->Stop(); if (done) done->Release(); }
        void begin() {
            typedef HRESULT(WINAPI * Fn)(LPCWSTR, REFIID, PROPVARIANT*, IActivateAudioInterfaceCompletionHandler*, IActivateAudioInterfaceAsyncOperation**);
            static Fn fn = (Fn)(void*)GetProcAddress(LoadLibraryW(L"Mmdevapi.dll"), "ActivateAudioInterfaceAsync"); born = nowNs();
#ifdef WINE_TEST
            if (pid == 13) { error = E_NOTIMPL; return; } live = true; at = nowNs(); return; // 13 açılmaz, 14 hep susar
#endif
            if (!fn) { error = E_NOTIMPL; return; }
            if (done) done->Release(); done = new Done; done->what = {1, pid, 0}; // süreç yakalama, alt süreçler dahil
            PROPVARIANT v; PropVariantInit(&v); v.vt = VT_BLOB; v.blob.cbSize = sizeof done->what; v.blob.pBlobData = (BYTE*)&done->what;
            error = fn(L"VAD\\Process_Loopback", __uuidof(IAudioClient), &v, done, &op);
        }
        void finish(HANDLE ev) { // açılış bittiyse akışı başlatır
            if (live || FAILED(error) || !done || WaitForSingleObject(done->ev, 0) != WAIT_OBJECT_0) { if (!live && SUCCEEDED(error) && nowNs() - born > 3000000000LL) error = HRESULT_FROM_WIN32(ERROR_TIMEOUT); return; }
            HRESULT r = E_FAIL; Com<IUnknown> u; error = op->GetActivateResult(&r, &u); if (SUCCEEDED(error)) error = r; if (SUCCEEDED(error)) error = u->QueryInterface(__uuidof(IAudioClient), (void**)&client); if (FAILED(error)) return;
            WAVEFORMATEXTENSIBLE w = {}; w.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE; w.Format.nChannels = 2; w.Format.nSamplesPerSec = 48000; w.Format.wBitsPerSample = 32; w.Format.nBlockAlign = 8; w.Format.nAvgBytesPerSec = 384000; w.Format.cbSize = 22; w.Samples.wValidBitsPerSample = 32; w.dwChannelMask = 3;
            static const GUID flt = {3, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}}; w.SubFormat = flt;
            error = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 2000000, 0, &w.Format, nullptr); if (SUCCEEDED(error)) error = client->SetEventHandle(ev);
            if (SUCCEEDED(error)) error = client->GetService(__uuidof(IAudioCaptureClient), (void**)&cap); if (SUCCEEDED(error)) error = client->Start(); live = SUCCEEDED(error);
        }
        HRESULT drain(Blend& b, std::vector<float>& t) {
#ifdef WINE_TEST
            while (nowNs() - at > 10000000) { at += 10000000; t.resize(960); for (int i = 0; i < 480; i++, ph++) t[i*2] = t[i*2+1] = (float)((pid == 14 ? 0 : .1) * std::sin(6.283185307 * pid * (ph % 48000) / 48000.0)); b.push(pid, t.data(), 480, nowNs()); } return S_OK;
#endif
            UINT32 k = 0; HRESULT h;
            while (SUCCEEDED(h = cap->GetNextPacketSize(&k)) && k) { BYTE* p; DWORD fl; h = cap->GetBuffer(&p, &k, &fl, nullptr, nullptr); if (FAILED(h)) return h; if (h == AUDCLNT_S_BUFFER_EMPTY) break; b.push(pid, fl & AUDCLNT_BUFFERFLAGS_SILENT ? nullptr : (const float*)p, (int)k, nowNs()); cap->ReleaseBuffer(k); }
            return h;
        }
    };
    HRESULT gather(uint32_t g) {
        std::vector<std::unique_ptr<Tap>> taps; Blend blend; std::vector<float> t, o; uint32_t have = ~0u; bool open = false;
        while (alive(g)) {
            WaitForSingleObject(ev, 4); int64_t now = nowNs(); uint32_t ver; std::vector<unsigned> want; { std::lock_guard<std::mutex> l(lm); ver = version; if (ver != have) want = list; }
            if (ver != have) {
                have = ver; for (size_t i = taps.size(); i-- > 0;) if (std::find(want.begin(), want.end(), taps[i]->pid) == want.end()) { blend.drop(taps[i]->pid); taps.erase(taps.begin() + i); }
                for (unsigned pid : want) if (std::none_of(taps.begin(), taps.end(), [&](const std::unique_ptr<Tap>& q) { return q->pid == pid; })) { taps.emplace_back(new Tap); taps.back()->pid = pid; taps.back()->begin(); }
            }
            size_t live = 0; HRESULT bad = S_OK;
            for (auto& q : taps) {
                if (!q->live) q->finish(ev); if (q->live) { HRESULT h = q->drain(blend, t); if (FAILED(h)) { q->live = false; q->error = h; } }
                if (FAILED(q->error)) { bad = q->error; if (!q->retryAt) { q->retryAt = now + 1000000000; blend.drop(q->pid); } else if (now > q->retryAt) { unsigned pid = q->pid; q.reset(new Tap); q->pid = pid; q->begin(); } }
                live += q->live;
            }
            if (live && !open) { open = true; src.epoch++; src.rate = 48000; state = State::Live; }
            error = bad; { std::lock_guard<std::mutex> l(lm); ready = ver == version && live == taps.size() && live > 0; } if (!live && FAILED(bad)) return bad; if (!open) continue;
            while (int n = blend.pull(o, now)) { src.ring.write(o.data(), n, now); float pk[2] = {0, 0}; for (int i = 0; i < n * 2; i++) pk[i & 1] = std::max(pk[i & 1], std::fabs(o[i])); holdPeak(src, pk); }
        }
        return S_OK;
    }
    Source& src; std::mutex lm; std::vector<unsigned> list; uint32_t version = 0;
};

class OutputNode : public Node {
public:
    std::atomic<float> peak[2];
    OutputNode(Params& p, Source* s, int b) : P(p), src(s), bus(b) { peak[0] = peak[1] = 0; }
protected:
    HRESULT run(const std::wstring& dev, uint32_t g) override {
        RenderStream s; HRESULT h = s.open(dev); if (FAILED(h)) return h;
        BusMixer mix(bus, (float)s.f.rate, s.periodMs); std::vector<float> t; if (FAILED(h = s.client->Start())) return h; state = State::Live;
        while (alive(g)) {
            WaitForSingleObject(s.ev, 100); UINT32 n; if (FAILED(h = s.room(n))) return h; if (!n) continue;
            t.resize((size_t)n * 2); mix.process(P, src, t.data(), n, nowNs());
            BYTE* p; if (FAILED(h = s.render->GetBuffer(n, &p))) return h; s.f.fromStereo(t.data(), n, p); s.render->ReleaseBuffer(n, 0);
            float pk[2] = {0, 0}; for (UINT32 i = 0; i < n * 2; i++) pk[i & 1] = std::max(pk[i & 1], std::fabs(t[i])); holdPeak(peak[0], pk[0]); holdPeak(peak[1], pk[1]); drops = mix.drops();
        }
        return S_OK;
    }
private:
    Params& P; Source* src; int bus;
};

// "K" yoluna gönderilen kanalları 48 kHz 24 bit WAV dosyasına yazar
class Recorder {
public:
    std::atomic<bool> on{false}, failed{false}; std::atomic<uint64_t> frames{0}; std::wstring path;
    bool start(Params& P, Source* src, const std::wstring& base) {
        stop(); path = base + L".wav"; if (!open()) return false;
        failed = false; frames = 0; ring.w = 0; on = true; std::wstring b = base;
        mixTh = std::thread([this, &P, src] {
            ThreadScope s; BusMixer mix(REC, 48000, 10); std::vector<float> t(960); int64_t t0 = nowNs(); uint64_t k = 0;
            while (on) { int64_t due = t0 + (int64_t)(++k * 10000000), w = due - nowNs(); if (w > 0) Sleep((DWORD)(w / 1000000 + 1)); mix.process(P, src, t.data(), 480, due); ring.write(t.data(), 480, due); }
        });
        fileTh = std::thread([this, b] {
            uint64_t r = 0; int part = 1; std::vector<BYTE> o;
            for (;;) {
                bool last = !on; uint64_t w = ring.w.load(std::memory_order_acquire); o.clear();
                for (; r < w; r++) for (int c = 0; c < 2; c++) { int32_t v = (int32_t)lrintf(ring.d[(size_t)(r & Ring::MASK) * 2 + c] * 8388607.f); o.push_back((BYTE)v); o.push_back((BYTE)(v >> 8)); o.push_back((BYTE)(v >> 16)); }
                if (!o.empty() && fwrite(o.data(), 1, o.size(), file) != o.size()) failed = true;
                bytes += (uint32_t)o.size(); frames = r; header();
                if (bytes > 3900000000u) { fclose(file); path = b + L" (" + std::to_wstring(++part) + L").wav"; if (!open()) failed = true; } // WAV en çok 4 GB
                if (last || failed) break; Sleep(250);
            }
            if (file) fclose(file); file = nullptr;
        });
        return true;
    }
    void stop() { if (!mixTh.joinable()) return; on = false; mixTh.join(); fileTh.join(); }
    ~Recorder() { stop(); }
private:
    bool open() { file = _wfopen(path.c_str(), L"wb"); bytes = 0; if (file) header(); return file != nullptr; }
    void header() { // düzenli güncellenir: program kapansa bile dosya açılır
        BYTE h[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0}; auto u = [&](int at, uint32_t v) { memcpy(h + at, &v, 4); };
        u(4, 36 + bytes); u(24, 48000); u(28, 288000); h[32] = 6; h[34] = 24; memcpy(h + 36, "data", 4); u(40, bytes);
        fseek(file, 0, SEEK_SET); fwrite(h, 1, 44, file); fseek(file, 0, SEEK_END); fflush(file);
    }
    Ring ring; std::thread mixTh, fileTh; FILE* file = nullptr; uint32_t bytes = 0;
};
