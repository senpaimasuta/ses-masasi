// Uygulama durumu: cihaz listesi, ayar dosyası ve motorun yönetimi
#pragma once
#include "engine.h"
#include "control.h"
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <shlobj.h>
#include <tlhelp32.h>

typedef std::wstring S;

// Windows'un ana çıkışını okumak ve değiştirmek. Değiştirmek için belgelenmiş bir yol yok; ses değiştirme araçlarının
// yıllardır kullandığı IPolicyConfig arayüzü kullanılır. Başarısız olursa yalnızca Tam denetim açılmaz.
namespace output {
#ifdef WINE_TEST // Wine'da bu arayüz yok: testte "Windows'un seçimi" bir dosyada tutulur
inline S fake(int role, const S* set = nullptr) { S f = L"C:\\varsayilan" + std::to_wstring(role) + L".txt"; wchar_t b[300] = L""; if (set) { FILE* o = _wfopen(f.c_str(), L"w"); if (!o) return L""; fputws(set->c_str(), o); fclose(o); return *set; } if (FILE* i = _wfopen(f.c_str(), L"r")) { fgetws(b, 300, i); fclose(i); } return b; }
#endif
inline S get(IMMDeviceEnumerator* en, int role) {
#ifdef WINE_TEST
    S v = fake(role); if (!v.empty()) return v;
#endif
    Com<IMMDevice> d; LPWSTR id = nullptr; S r;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, role ? eCommunications : eConsole, &d)) && SUCCEEDED(d->GetId(&id))) { r = id; CoTaskMemFree(id); }
    return r;
}
struct PolicyConfig : IUnknown { // yalnızca SetDefaultEndpoint çağrılır, öncekiler sırayı tutmak içindir
    virtual HRESULT STDMETHODCALLTYPE unused1() = 0; virtual HRESULT STDMETHODCALLTYPE unused2() = 0; virtual HRESULT STDMETHODCALLTYPE unused3() = 0; virtual HRESULT STDMETHODCALLTYPE unused4() = 0; virtual HRESULT STDMETHODCALLTYPE unused5() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused6() = 0; virtual HRESULT STDMETHODCALLTYPE unused7() = 0; virtual HRESULT STDMETHODCALLTYPE unused8() = 0; virtual HRESULT STDMETHODCALLTYPE unused9() = 0; virtual HRESULT STDMETHODCALLTYPE unused10() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(LPCWSTR id, ERole role) = 0;
};
inline bool set(IMMDeviceEnumerator* en, int role, const S& id) {
#ifdef WINE_TEST
    return !fake(role, &id).empty();
#endif
    static const GUID cls = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}}, iid = {0xf8679f50, 0x850a, 0x41cf, {0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8}};
    Com<PolicyConfig> pc; if (FAILED(CoCreateInstance(cls, nullptr, CLSCTX_ALL, iid, (void**)&pc))) return false;
    if (role) { if (FAILED(pc->SetDefaultEndpoint(id.c_str(), eCommunications))) return false; }
    else if (FAILED(pc->SetDefaultEndpoint(id.c_str(), eConsole)) || FAILED(pc->SetDefaultEndpoint(id.c_str(), eMultimedia))) return false;
    for (int i = 0; i < 50; i++) { if (get(en, role) == id) return true; Sleep(20); } // Windows'un değişikliği işlemesini bekle
    return false;
}
inline bool voicemeeterOpen() {
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (h == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e; e.dwSize = sizeof e; bool on = false; for (BOOL k = Process32FirstW(h, &e); k && !on; k = Process32NextW(h, &e)) on = lowerAscii(e.szExeFile).compare(0, 11, L"voicemeeter") == 0;
    CloseHandle(h); return on;
}
}
// Çalışan süreçler ve bir çıkışta ses çalan uygulamalar
class Programs {
    std::map<unsigned, Proc> known;
#ifdef WINE_TEST // testte sahte süreçler: her satırda numara, üst süreç, ad, ses çalıyor mu
    template <class F> static void fake(F f) { if (FILE* i = _wfopen(L"C:\\surecler.txt", L"r")) { unsigned a, b; int c; wchar_t n[100]; while (fwscanf(i, L"%u %u %99ls %d", &a, &b, n, &c) == 4) f(a, b, n, c); fclose(i); } }
#endif
public:
    static bool supported() { // süreç başına yakalama Windows 10 2004 ile geldi
#ifdef WINE_TEST
        return true;
#endif
        typedef LONG(WINAPI * Fn)(OSVERSIONINFOW*); OSVERSIONINFOW v{}; v.dwOSVersionInfoSize = sizeof v; Fn f = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"); return f && !f(&v) && v.dwBuildNumber >= 19041;
    }
    std::vector<Proc> list() {
        std::vector<Proc> v;
#ifdef WINE_TEST
        fake([&](unsigned a, unsigned b, const wchar_t* n, int) { v.push_back({a, b, 0, n}); }); v.push_back({(unsigned)GetCurrentProcessId(), 1, 0, L"sesmasasi.exe"}); return v;
#endif
        HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (h == INVALID_HANDLE_VALUE) return v; std::map<unsigned, Proc> now; PROCESSENTRY32W e; e.dwSize = sizeof e;
        for (BOOL k = Process32FirstW(h, &e); k; k = Process32NextW(h, &e)) {
            Proc p{(unsigned)e.th32ProcessID, (unsigned)e.th32ParentProcessID, 0, lowerAscii(e.szExeFile)}; auto old = known.find(p.pid);
            if (old != known.end() && old->second.parent == p.parent && old->second.exe == p.exe) p.born = old->second.born;
            else if (HANDLE q = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.pid)) { FILETIME c, x, y, z; if (GetProcessTimes(q, &c, &x, &y, &z)) p.born = (uint64_t)c.dwHighDateTime << 32 | c.dwLowDateTime; CloseHandle(q); }
            now[p.pid] = p; v.push_back(p);
        }
        CloseHandle(h); known.swap(now); return v;
    }
    static std::vector<unsigned> sounds(IMMDeviceEnumerator* en, const S& device) {
        std::vector<unsigned> v;
#ifdef WINE_TEST
        fake([&](unsigned a, unsigned, const wchar_t*, int on) { if (on) v.push_back(a); }); return v;
#endif
        Com<IMMDevice> d; Com<IAudioSessionManager2> m; Com<IAudioSessionEnumerator> e; int n = 0;
        if (FAILED(en->GetDevice(device.c_str(), &d)) || FAILED(d->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&m)) || FAILED(m->GetSessionEnumerator(&e)) || FAILED(e->GetCount(&n))) return v;
        for (int i = 0; i < n; i++) {
            Com<IAudioSessionControl> c; Com<IAudioSessionControl2> c2; AudioSessionState st; DWORD pid = 0; if (FAILED(e->GetSession(i, &c)) || FAILED(c->GetState(&st)) || st == AudioSessionStateExpired || FAILED(c->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&c2)) || c2->IsSystemSoundsSession() == S_OK || FAILED(c2->GetProcessId(&pid)) || !pid) continue;
            v.push_back((unsigned)pid);
        }
        return v;
    }
    static S title(unsigned pid, const S& exe) { // "Discord" gibi okunur ad, yoksa dosya adı
        S r; wchar_t path[600]; DWORD n = 600;
#ifndef WINE_TEST
        if (HANDLE q = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            if (QueryFullProcessImageNameW(q, 0, path, &n)) { DWORD z, size = GetFileVersionInfoSizeW(path, &z); std::vector<BYTE> b(size); struct { WORD lang, page; }* tr; UINT len; wchar_t* t; wchar_t key[80];
                if (size && GetFileVersionInfoW(path, 0, size, b.data()) && VerQueryValueW(b.data(), L"\\VarFileInfo\\Translation", (void**)&tr, &len) && len >= 4) { swprintf(key, 80, L"\\StringFileInfo\\%04x%04x\\FileDescription", tr->lang, tr->page); if (VerQueryValueW(b.data(), key, (void**)&t, &len) && len) r = cleanName(t); } }
            CloseHandle(q); }
#endif
        (void)path; (void)n; if (r.empty()) { r = exe.size() > 4 && exe.compare(exe.size() - 4, 4, L".exe") == 0 ? exe.substr(0, exe.size() - 4) : exe; if (!r.empty()) r[0] = (wchar_t)(size_t)CharUpperW((LPWSTR)(size_t)r[0]); } return r;
    }
};
struct Device { S id, name, kind; S full() const { return kind.empty() || kind == name ? name : name + L"  (" + kind + L")"; } };

class App {
public:
    Params P; Source src[SOURCES]; InputNode in[APP] = {{src[MIC], false}, {src[AUX], false}, {src[PC], true}};
    OutputNode out[BUSES] = {{P, src, 0}, {P, src, 1}, {P, src, 2}, {P, src, 3}}; Recorder rec;
    ProcessNode appIn[APPS] = {{src[APP]}, {src[APP + 1]}, {src[APP + 2]}}, rest{src[REST]}; Programs programs; S appExe[APPS], appName[APPS]; bool appOpen[APPS] = {}; // ayrı kanalı olan uygulamalar
    enum Split { Off, Opening, Working, Trapped, Broken } split = Off; S trappedBy;
    std::vector<Device> outs, ins; S defOut, inId[APP], busId[BUSES]; // inId[PC] boşsa Windows ana çıkışı izlenir
    Com<IAudioEndpointVolume> vol[BUSES]; bool direct[BUSES] = {}; bool power = true, full = false, trayOnClose = true, hotkey = false, traySeen = false; int winW = 0, winH = 0, theme = 0; // theme 0: Windows ile aynı, 1: açık, 2: koyu
    Com<IMMDeviceEnumerator> en; S scene; // son seçilen sahne
    DefaultGuard guard{guardOps()};      // tam denetim: full istek, guard.active() gerçek durum

    bool init() {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en))) return false;
        for (auto& n : in) n.launch(); for (auto& n : appIn) n.launch(); rest.launch(); for (auto& n : out) n.launch();
        list(); load(); healOutput(); if (full && power) enterFull(); apply(); return true;
    }
    void shutdown() { rec.stop(); leaveFull(); for (auto& n : in) n.quit(); for (auto& n : appIn) n.quit(); rest.quit(); for (auto& n : out) n.quit(); save(); }
    void list() {
        outs = enumerate(eRender); ins = enumerate(eCapture); defOut = output::get(en.p, 0);
    }
    S pcSource() const { return inId[PC].empty() ? defOut : inId[PC]; }
    static const Device* find(const std::vector<Device>& v, const S& id) { for (auto& d : v) if (d.id == id) return &d; return nullptr; }
    // Ayarları motora uygular. Bilgisayar sesinin alındığı cihaz aynı zamanda bir çıkışsa oraya yeniden çalmayız (yankı olur).
    void apply() {
        S pc = pcSource();
        for (int i = 0; i < APP; i++) { S id = i == PC ? pc : inId[i]; in[i].set(power && find(i == PC ? outs : ins, id) ? id : L""); }
        for (int b = 0; b < BUSES; b++) {
            direct[b] = !busId[b].empty() && busId[b] == pc; bool here = find(outs, busId[b]);
            out[b].set(power && here && !direct[b] ? busId[b] : L""); vol[b].reset();
            if (direct[b] && here) { Com<IMMDevice> d; if (SUCCEEDED(en->GetDevice(busId[b].c_str(), &d))) d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&vol[b]); }
        }
    }
    // ---- Tam denetim: Windows sesi sanal aygıta çalar, mikser oradan alıp bütün kulaklıklara kendisi verir
    enum Full { Done, NoVirtual, VoicemeeterOpen, Refused };
    Full enterFull() {
        if (guard.active()) return Done;
        list(); const Device* best = nullptr; int top = 0; bool blocked = false, vm = output::voicemeeterOpen();
        for (auto& d : outs) {
            int s = virtualScore(d.name, d.kind); bool used = false; for (auto& b : busId) used |= b == d.id && d.id != defOut; // Discord'a ayrılmış kabloya dokunma
            if (!s || used) continue; if (vm && isVoicemeeter(d.name, d.kind)) { blocked = true; continue; }
            if (s > top) { top = s; best = &d; }
        }
        if (!best) return blocked ? VoicemeeterOpen : NoVirtual;
        S virt = best->id; if (!guard.enter(virt)) return Refused;
        S real = guard.record().main; int slot = -1; inId[PC].clear();
        for (auto& b : busId) if (b == virt) b.clear();
        for (int b = 0; b < BUSES && slot < 0; b++) if (busId[b] == real) slot = b;
        for (int b = 0; b < BUSES && slot < 0; b++) if (busId[b].empty()) pickBus(slot = b, real);
        if (slot >= 0) { P.strip[PC].route[slot] = true; P.bus[slot].mute = false; if (P.bus[slot].gain <= -60) P.bus[slot].gain = 0; } // eski ana çıkış susmasın
        split = Off; openSystemVolume(true); list(); apply(); in[PC].probe = InputNode::Asked; deadline = GetTickCount() + 6000; return Done;
    }
    bool leaveFull() {
        deadline = 0; in[PC].probe = InputNode::Idle; P.system = 0; stopApps(); if (!guard.active()) return true;
        if (sysVol) { sysVol->SetMasterVolumeLevelScalar(oldLevel, nullptr); sysVol->SetMute(oldMute, nullptr); sysVol.reset(); }
        bool ok = guard.leave(); list(); apply(); return ok;
    }
    // Cihazlar değişince çağrılır. Kullanıcı ana çıkışı kendisi değiştirdiyse onun seçimi kalır: true döner.
    bool devicesChanged() {
        list(); bool off = false;
        if (guard.lost()) { off = full; full = false; leaveFull(); }
        else if (guard.active() && (!full || !power)) leaveFull(); // önceki geri alma yarım kaldıysa
        else if (full && power) enterFull();
        return off;
    }
    // Saniyede birkaç kez çağrılır: Windows ses tuşlarını izler. Sanal aygıt sesi geçirmiyorsa her şeyi geri alır ve true döner.
    bool poll() {
        if (guard.active() && sysVol) {
            float db = 0, lo, hi, st, sc = 1; BOOL m = FALSE; sysVol->GetMasterVolumeLevel(&db); sysVol->GetVolumeRange(&lo, &hi, &st); sysVol->GetMasterVolumeLevelScalar(&sc); sysVol->GetMute(&m);
            P.system = m || sc <= 0 ? -60.f : std::max(-59.f, std::min(0.f, db - hi)); systemPercent = m ? 0 : (int)lrintf(sc * 100);
        }
        if (!deadline) return false;
        int s = in[PC].probe; if (s == InputNode::Passed) { deadline = 0; return false; }
        if (s != InputNode::Broken && (int)(GetTickCount() - deadline) < 0) return false;
        full = false; leaveFull(); return true;
    }
    int systemPercent = 100;

    // ---- Uygulama kanalları: seçilen uygulamalar ve kalan sesler ayrı ayrı yakalanır. Yakalama hazır olana dek ya da
    // bozulursa bilgisayar sesi eskisi gibi tek parça çalar, yani ses hiç kesilmez.
    Node& node(int p) { return p < APP ? (Node&)in[p] : p < STRIPS ? (Node&)appIn[p - APP] : (Node&)out[p - STRIPS]; }
    bool shown(int strip) const { return strip < APP || !appExe[strip - APP].empty(); }
    int freeRow() const { for (int k = 0; k < APPS; k++) if (appExe[k].empty()) return k; return -1; }
    struct Choice { S exe, name; };
    std::vector<Choice> playing() { // şu an ses oturumu açık olan uygulamalar
        std::vector<Choice> v; auto procs = programs.list(); for (unsigned sound : Programs::sounds(en.p, pcSource())) { S e = ownerExe(procs, sound); if (e.empty() || e == L"explorer.exe" || sound == GetCurrentProcessId() || std::any_of(v.begin(), v.end(), [&](const Choice& c) { return c.exe == e; })) continue;
            unsigned pid = sound; for (auto& p : procs) if (p.exe == e) { pid = p.pid; break; } v.push_back({e, Programs::title(pid, e)}); }
        std::sort(v.begin(), v.end(), [](const Choice& a, const Choice& b) { return lstrcmpiW(a.name.c_str(), b.name.c_str()) < 0; }); return v;
    }
    void setApp(int k, const Choice& c) { // boş seçim satırı kaldırır. Ayarlar uygulamayla birlikte hatırlanır, ilk kez eklenen Bilgisayar'ın ayarlarıyla başlar.
        save(); stopApps(); split = Off; appExe[k] = c.exe; appName[k] = c.name; StripParams &p = P.strip[APP + k], &q = P.strip[PC];
        if (!c.exe.empty()) { p.gain = q.gain.load(); p.bass = q.bass.load(); p.mid = q.mid.load(); p.treble = q.treble.load(); p.comp = q.comp.load(); p.pan = q.pan.load(); p.duck = q.duck.load(); p.mute = q.mute.load(); p.mono = q.mono.load(); p.solo = q.solo.load(); for (int r = 0; r < ROUTES; r++) p.route[r] = q.route[r].load(); stripIo(false, file(), APP + k); }
        save(); pollApps();
    }
    void stopApps() { P.apps = false; for (auto& n : appIn) n.follow({}); rest.follow({}); for (bool& b : appOpen) b = false; since = quiet = 0; if (split != Broken) split = Off; }
    void pollApps() { // saniyede birkaç kez: açılan ve kapanan uygulamaları izler
        std::vector<S> exes(appExe, appExe + APPS); bool any = false; for (auto& e : exes) any |= !e.empty(); if (!any || !power || !guard.active() || deadline || split == Broken) { if (P.apps || split != Broken) stopApps(); return; }
        auto procs = programs.list(); CapturePlan plan = planCapture(procs, GetCurrentProcessId(), Programs::sounds(en.p, guard.record().virt), exes); if (!plan.trapped.empty()) { stopApps(); split = Trapped; trappedBy = plan.trapped; return; } if (!plan.any) { stopApps(); return; }
        bool ready = true; float parts = 0, whole = src[PC].loud.exchange(0); DWORD now = GetTickCount(); if (!now) now = 1;
        for (int k = 0; k <= APPS; k++) {
            ProcessNode& n = k < APPS ? appIn[k] : rest; auto& v = k < APPS ? plan.app[k] : plan.rest; n.follow(v); if (k < APPS) appOpen[k] = !v.empty(); if (v.empty()) continue;
            ready &= n.ready; parts += src[k < APPS ? APP + k : REST].loud.exchange(0);
        }
        bool deaf = P.syncMask < 0 && missing(whole, parts); // ana çıkışta duyulan bir ses yakalanamıyor
        if (ready) since = 0; else if (!since) since = now; if (!deaf) quiet = 0; else if (!quiet) quiet = now;
        if ((since && now - since > 4000) || (quiet && now - quiet > 4000)) { stopApps(); split = Broken; return; }
        if (ready && !deaf) P.apps = true; split = P.apps ? Working : Opening;
    }

    // ---- Kulaklık başına hatırlanan gecikme
    void pickBus(int b, const S& id) { busId[b] = id; P.bus[b].delay = 0; if (!id.empty()) { wchar_t t[32]; GetPrivateProfileStringW(L"gecikme", id.c_str(), L"0", t, 32, file().c_str()); P.bus[b].delay = std::max(0.f, std::min(500.f, _wtoi(t) / 100.f)); } }

    // ---- Sahneler: her biri %APPDATA%\SesMasasi\sahneler altında bir dosya. Cihazlar ve gecikmeler sahneye girmez.
    static S sceneFile(const S& name) { return folder(CSIDL_APPDATA, L"SesMasasi\\sahneler") + L"\\" + name + L".ini"; }
    static std::vector<S> scenes() {
        std::vector<S> v; WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW(sceneFile(L"*").c_str(), &f);
        if (h != INVALID_HANDLE_VALUE) { do { S n = f.cFileName; if (n.size() > 4) v.push_back(n.substr(0, n.size() - 4)); } while (FindNextFileW(h, &f)); FindClose(h); }
        return v;
    }
    void saveScene(const S& name) { mixIo(true, sceneFile(name)); scene = name; save(); }
    void loadScene(const S& name) { mixIo(false, sceneFile(name)); scene = name; save(); }
    void deleteScene(const S& name) { DeleteFileW(sceneFile(name).c_str()); if (scene == name) scene.clear(); save(); }

    void retry() { for (auto& n : in) if (n.state == State::Failed) n.restart(); for (auto& n : out) if (n.state == State::Failed) n.restart(); }

    static S folder(int csidl, const wchar_t* sub) { // son klasörü oluşturur
        wchar_t p[MAX_PATH] = L""; SHGetFolderPathW(nullptr, csidl, nullptr, 0, p); S d = S(p) + L"\\" + sub; CreateDirectoryW(d.c_str(), nullptr); return d; }
    S recFolder() const { return folder(CSIDL_MYMUSIC, L"Ses Masası"); }
    bool record() { SYSTEMTIME t; GetLocalTime(&t); wchar_t b[80]; swprintf(b, 80, L"\\Kayıt %04d-%02d-%02d %02d.%02d.%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); return rec.start(P, src, recFolder() + b); }

    void save() { io(true); }
    void load() {
        for (int i = 0; i < STRIPS; i++) { for (int r = 0; r < BUSES; r++) P.strip[i].route[r] = i >= PC; P.strip[i].route[REC] = true; }
        busId[0] = virtualDefault() ? S() : defOut; io(false); starterScenes();
    }
private:
    Com<IAudioEndpointVolume> sysVol; float oldLevel = 1; BOOL oldMute = FALSE; DWORD deadline = 0, since = 0, quiet = 0;
    bool virtualDefault() const { auto* d = find(outs, defOut); return d && virtualScore(d->name, d->kind); }
    static S file() { return folder(CSIDL_APPDATA, L"SesMasasi") + L"\\ayar.ini"; }
    DefaultGuard::Ops guardOps() {
        DefaultGuard::Ops o; o.get = [this](int r) { return output::get(en.p, r); }; o.set = [this](int r, const S& id) { return output::set(en.p, r, id); };
        o.store = [](const OutputRecord& r) {
            S f = file(); if (r.virt.empty()) WritePrivateProfileStringW(L"anacikis", nullptr, nullptr, f.c_str());
            else { WritePrivateProfileStringW(L"anacikis", L"eski", r.main.c_str(), f.c_str()); WritePrivateProfileStringW(L"anacikis", L"iletisim", r.comm.c_str(), f.c_str()); WritePrivateProfileStringW(L"anacikis", L"sanal", r.virt.c_str(), f.c_str()); }
            WritePrivateProfileStringW(nullptr, nullptr, nullptr, f.c_str()); // hemen diske
        };
        o.present = [this](const S& id) { Com<IMMDevice> d; DWORD st = 0; return SUCCEEDED(en->GetDevice(id.c_str(), &d)) && SUCCEEDED(d->GetState(&st)) && st == DEVICE_STATE_ACTIVE; };
        o.spare = [this](const S& no) { auto real = enumerate(eRender); for (auto& b : busId) for (auto& d : real) if (d.id == b && b != no && !virtualScore(d.name, d.kind)) return b; for (auto& d : real) if (d.id != no && !virtualScore(d.name, d.kind)) return d.id; return S(); };
        return o;
    }
    void healOutput() { // program geçen sefer kapanamadan durduysa ana çıkış hâlâ sanal aygıttadır
        S f = file(); auto get = [&](const wchar_t* k) { wchar_t b[300]; GetPrivateProfileStringW(L"anacikis", k, L"", b, 300, f.c_str()); return S(b); }; OutputRecord r{get(L"sanal"), get(L"eski"), get(L"iletisim")};
        if (r.virt.empty()) return; guard.recall(r); openSystemVolume(false); leaveFull();
    }
    void openSystemVolume(bool fresh) { // sanal aygıtın düzeyi %100'e alınır, eskisi saklanır
        S f = file(); wchar_t b[32]; Com<IMMDevice> d; sysVol.reset(); oldLevel = 1; oldMute = FALSE;
        if (FAILED(en->GetDevice(guard.record().virt.c_str(), &d)) || FAILED(d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&sysVol))) return;
        if (fresh) {
            sysVol->GetMasterVolumeLevelScalar(&oldLevel); sysVol->GetMute(&oldMute); WritePrivateProfileStringW(L"anacikis", L"duzey", std::to_wstring((int)lrintf(oldLevel * 1000)).c_str(), f.c_str()); WritePrivateProfileStringW(L"anacikis", L"sustur", oldMute ? L"1" : L"0", f.c_str());
            sysVol->SetMute(FALSE, nullptr); sysVol->SetMasterVolumeLevelScalar(1.f, nullptr);
        } else { GetPrivateProfileStringW(L"anacikis", L"duzey", L"1000", b, 32, f.c_str()); oldLevel = std::max(0.f, std::min(1.f, _wtoi(b) / 1000.f)); GetPrivateProfileStringW(L"anacikis", L"sustur", L"0", b, 32, f.c_str()); oldMute = b[0] == L'1'; }
    }
    void starterScenes() { // ilk açılışta üç hazır sahne; yalnızca ses işleme ayarları, yollara ve faderlere dokunmaz
        wchar_t b[8]; S f = file(); GetPrivateProfileStringW(L"genel", L"sahneler_hazir", L"0", b, 8, f.c_str()); if (b[0] == L'1') return;
        struct Row { const wchar_t* name; int strip, bass, mid, treble, gate, comp, duck; };
        static const Row rows[] = {{L"Oyun", MIC, 0, 0, 0, 400, 400, 0}, {L"Oyun", PC, 0, 0, 0, 0, 0, 0}, {L"Yayın", MIC, 0, 0, 200, 400, 450, 0}, {L"Yayın", PC, 0, 0, 0, 0, 0, 1200}, {L"Gece", MIC, 0, 0, 0, 400, 400, 0}, {L"Gece", PC, -600, 0, 0, 0, 500, 0}};
        for (auto& r : rows) { S to = sceneFile(r.name), sec = L"giris" + std::to_wstring(r.strip + 1); auto put = [&](const wchar_t* k, int v) { WritePrivateProfileStringW(sec.c_str(), k, std::to_wstring(v).c_str(), to.c_str()); };
            put(L"bas", r.bass); put(L"orta", r.mid); put(L"tiz", r.treble); put(L"kapi", r.gate); put(L"sikistir", r.comp); put(L"kis", r.duck); }
        WritePrivateProfileStringW(L"genel", L"sahneler_hazir", L"1", f.c_str());
    }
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
    struct Ini { // aynı satır hem okur hem yazar
        bool w; S f, sec;
        void str(const S& k, S& v) { if (w) WritePrivateProfileStringW(sec.c_str(), k.c_str(), v.c_str(), f.c_str()); else { wchar_t b[512]; GetPrivateProfileStringW(sec.c_str(), k.c_str(), v.c_str(), b, 512, f.c_str()); v = b; } }
        void num(const wchar_t* k, std::atomic<float>& v, float lo, float hi) { S s = std::to_wstring((int)lrintf(v * 100)); str(k, s); if (!w) v = std::max(lo, std::min(hi, (float)_wtoi(s.c_str()) / 100.f)); }
        template <class B> void bit(const S& k, B& v) { S s = v ? L"1" : L"0"; str(k, s); if (!w) v = s == L"1"; }
        void whole(const wchar_t* k, int& v) { S s = std::to_wstring(v); str(k, s); v = _wtoi(s.c_str()); }
    };
    void stripIo(bool w, const S& f, int i) {
        if (!shown(i)) return; Ini n{w, f, i < APP ? L"giris" + std::to_wstring(i + 1) : L"uygulama:" + appExe[i - APP]}; StripParams& p = P.strip[i];
        n.num(L"ses", p.gain, -60, 12); n.num(L"bas", p.bass, -12, 12); n.num(L"orta", p.mid, -12, 12); n.num(L"tiz", p.treble, -12, 12); n.num(L"kapi", p.gate, 0, 10); n.num(L"sikistir", p.comp, 0, 10); n.num(L"denge", p.pan, -1, 1); n.num(L"kis", p.duck, 0, 30);
        n.bit(L"sessiz", p.mute); n.bit(L"mono", p.mono); for (int r = 0; r < ROUTES; r++) n.bit(L"yol" + std::to_wstring(r + 1), p.route[r]);
    }
    void mixIo(bool w, const S& f) { // sahnelerin de ayar dosyasının da ortak kısmı
        Ini n{w, f, S()}; for (int i = 0; i < STRIPS; i++) stripIo(w, f, i);
        for (int b = 0; b < BUSES; b++) { n.sec = L"cikis" + std::to_wstring(b + 1); BusParams& p = P.bus[b]; n.num(L"ses", p.gain, -60, 12); n.num(L"bas", p.bass, -12, 12); n.num(L"tiz", p.treble, -12, 12); n.bit(L"sessiz", p.mute); n.bit(L"mono", p.mono); }
    }
    static void wide(const S& f) { // dosya UTF-16 olsun ki sahne adlarında her harf saklansın; 1.0'ın dosyası bir kez çevrilir
        std::string old; if (FILE* i = _wfopen(f.c_str(), L"rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, i)) > 0) old.append(b, n); fclose(i); if (old.compare(0, 2, "\xFF\xFE") == 0) return; }
        S t((size_t)MultiByteToWideChar(CP_ACP, 0, old.data(), (int)old.size(), nullptr, 0), 0); MultiByteToWideChar(CP_ACP, 0, old.data(), (int)old.size(), &t[0], (int)t.size());
        S tmp = f + L".yeni"; FILE* o = _wfopen(tmp.c_str(), L"wb"); if (!o) return; bool ok = fwrite("\xFF\xFE", 1, 2, o) == 2 && fwrite(t.data(), 2, t.size(), o) == t.size(); ok = !fclose(o) && ok;
        if (!ok || !MoveFileExW(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp.c_str());
    }
    void io(bool w) {
        S f = file(); wide(f);
        Ini n{w, f, S()}; for (int k = 0; k < APPS; k++) { n.sec = L"giris" + std::to_wstring(APP + k + 1); n.str(L"uygulama", appExe[k]); n.str(L"ad", appName[k]); }
        mixIo(w, f);
        for (int i = 0; i < APP; i++) { n.sec = L"giris" + std::to_wstring(i + 1); n.str(L"cihaz", inId[i]); }
        for (int b = 0; b < BUSES; b++) { n.sec = L"cikis" + std::to_wstring(b + 1); n.str(L"cihaz", busId[b]); n.num(L"gecikme", P.bus[b].delay, 0, 500); if (w && !busId[b].empty()) { n.sec = L"gecikme"; n.num(busId[b].c_str(), P.bus[b].delay, 0, 500); } }
        n.sec = L"genel"; n.bit(L"motor", power); n.bit(L"tam", full); n.bit(L"tepsi", trayOnClose); n.bit(L"tepsi_goruldu", traySeen); n.bit(L"kisayol", hotkey); n.str(L"sahne", scene); n.whole(L"gorunum", theme); n.whole(L"pencere_en", winW); n.whole(L"pencere_boy", winH); if (theme < 0 || theme > 2) theme = 0;
    }
};
