// Uygulama durumu: cihaz listesi, ayar dosyası ve motorun yönetimi
#pragma once
#include "engine.h"
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <shlobj.h>

typedef std::wstring S;
struct Device { S id, name, kind; S full() const { return kind.empty() || kind == name ? name : name + L"  (" + kind + L")"; } };

class App {
public:
    Params P; Source src[STRIPS]; InputNode in[STRIPS] = {{src[MIC], false}, {src[AUX], false}, {src[PC], true}};
    OutputNode out[BUSES] = {{P, src, 0}, {P, src, 1}, {P, src, 2}, {P, src, 3}}; Recorder rec;
    std::vector<Device> outs, ins; S defOut, inId[STRIPS], busId[BUSES]; // inId[PC] boşsa Windows ana çıkışı izlenir
    Com<IAudioEndpointVolume> vol[BUSES]; bool direct[BUSES] = {}; bool power = true, trayOnClose = true, hotkey = false, traySeen = false; int winW = 0, winH = 0;
    Com<IMMDeviceEnumerator> en;

    bool init() {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en))) return false;
        for (auto& n : in) n.launch(); for (auto& n : out) n.launch();
        list(); load(); apply(); return true;
    }
    void shutdown() { rec.stop(); for (auto& n : in) n.quit(); for (auto& n : out) n.quit(); save(); }
    void list() {
        outs = enumerate(eRender); ins = enumerate(eCapture); defOut.clear(); Com<IMMDevice> d; LPWSTR id;
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &d)) && SUCCEEDED(d->GetId(&id))) { defOut = id; CoTaskMemFree(id); }
    }
    S pcSource() const { return inId[PC].empty() ? defOut : inId[PC]; }
    static const Device* find(const std::vector<Device>& v, const S& id) { for (auto& d : v) if (d.id == id) return &d; return nullptr; }
    // Ayarları motora uygular. Bilgisayar sesinin alındığı cihaz aynı zamanda bir çıkışsa oraya yeniden çalmayız (yankı olur).
    void apply() {
        S pc = pcSource();
        for (int i = 0; i < STRIPS; i++) { S id = i == PC ? pc : inId[i]; in[i].set(power && find(i == PC ? outs : ins, id) ? id : L""); }
        for (int b = 0; b < BUSES; b++) {
            direct[b] = !busId[b].empty() && busId[b] == pc; bool here = find(outs, busId[b]);
            out[b].set(power && here && !direct[b] ? busId[b] : L""); vol[b].reset();
            if (direct[b] && here) { Com<IMMDevice> d; if (SUCCEEDED(en->GetDevice(busId[b].c_str(), &d))) d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&vol[b]); }
        }
    }
    void retry() { for (auto& n : in) if (n.state == State::Failed) n.restart(); for (auto& n : out) if (n.state == State::Failed) n.restart(); }

    static S folder(int csidl, const wchar_t* sub) { wchar_t p[MAX_PATH] = L""; SHGetFolderPathW(nullptr, csidl, nullptr, 0, p); S d = S(p) + L"\\" + sub; CreateDirectoryW(d.c_str(), nullptr); return d; }
    S recFolder() const { return folder(CSIDL_MYMUSIC, L"Ses Masası"); }
    bool record() { SYSTEMTIME t; GetLocalTime(&t); wchar_t b[80]; swprintf(b, 80, L"\\Kayıt %04d-%02d-%02d %02d.%02d.%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); return rec.start(P, src, recFolder() + b); }

    void save() { io(true); }
    void load() {
        for (int i = 0; i < STRIPS; i++) { for (int r = 0; r < BUSES; r++) P.strip[i].route[r] = i == PC; P.strip[i].route[REC] = true; }
        busId[0] = defOut; io(false);
    }
private:
    std::vector<Device> enumerate(EDataFlow flow) {
        std::vector<Device> v; Com<IMMDeviceCollection> c; UINT n = 0; if (SUCCEEDED(en->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &c))) c->GetCount(&n);
        for (UINT i = 0; i < n; i++) {
            Com<IMMDevice> m; LPWSTR id; if (FAILED(c->Item(i, &m)) || FAILED(m->GetId(&id))) continue; Device d; d.id = id; CoTaskMemFree(id);
            Com<IPropertyStore> ps; if (SUCCEEDED(m->OpenPropertyStore(STGM_READ, &ps))) {
                auto get = [&](const PROPERTYKEY& k) { PROPVARIANT p; PropVariantInit(&p); S r; if (SUCCEEDED(ps->GetValue(k, &p)) && p.vt == VT_LPWSTR && p.pwszVal) r = p.pwszVal; PropVariantClear(&p); return r; };
                d.name = get(PKEY_DeviceInterface_FriendlyName); d.kind = get(PKEY_Device_DeviceDesc); if (d.name.empty()) { d.name = get(PKEY_Device_FriendlyName); d.kind.clear(); }
            }
            if (d.name.empty()) d.name = L"Adsız cihaz"; v.push_back(d);
        }
        return v;
    }
    void io(bool w) { // aynı liste hem okur hem yazar
        S f = folder(CSIDL_APPDATA, L"SesMasasi") + L"\\ayar.ini"; S sec;
        auto str = [&](const wchar_t* k, S& v) { if (w) WritePrivateProfileStringW(sec.c_str(), k, v.c_str(), f.c_str()); else { wchar_t b[512]; GetPrivateProfileStringW(sec.c_str(), k, v.c_str(), b, 512, f.c_str()); v = b; } };
        auto num = [&](const wchar_t* k, std::atomic<float>& v, float lo, float hi) { S s = std::to_wstring((int)lrintf(v * 100)); str(k, s); v = std::max(lo, std::min(hi, (float)_wtoi(s.c_str()) / 100.f)); };
        auto bit = [&](const wchar_t* k, auto& v) { S s = v ? L"1" : L"0"; str(k, s); v = s == L"1"; };
        auto whole = [&](const wchar_t* k, int& v) { S s = std::to_wstring(v); str(k, s); v = _wtoi(s.c_str()); };
        for (int i = 0; i < STRIPS; i++) {
            sec = L"giris" + std::to_wstring(i + 1); StripParams& p = P.strip[i]; str(L"cihaz", inId[i]);
            num(L"ses", p.gain, -60, 12); num(L"bas", p.bass, -12, 12); num(L"orta", p.mid, -12, 12); num(L"tiz", p.treble, -12, 12); num(L"kapi", p.gate, 0, 10); num(L"sikistir", p.comp, 0, 10); num(L"denge", p.pan, -1, 1); num(L"kis", p.duck, 0, 30);
            bit(L"sessiz", p.mute); bit(L"mono", p.mono); for (int r = 0; r < ROUTES; r++) bit((L"yol" + std::to_wstring(r + 1)).c_str(), p.route[r]);
        }
        for (int b = 0; b < BUSES; b++) { sec = L"cikis" + std::to_wstring(b + 1); BusParams& p = P.bus[b]; str(L"cihaz", busId[b]); num(L"ses", p.gain, -60, 12); num(L"bas", p.bass, -12, 12); num(L"tiz", p.treble, -12, 12); num(L"gecikme", p.delay, 0, 500); bit(L"sessiz", p.mute); bit(L"mono", p.mono); }
        sec = L"genel"; bit(L"motor", power); bit(L"tepsi", trayOnClose); bit(L"tepsi_goruldu", traySeen); bit(L"kisayol", hotkey); whole(L"genislik", winW); whole(L"yukseklik", winH);
    }
};
