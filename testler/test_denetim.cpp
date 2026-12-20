// Tam denetim, eşitleme ve sahne adı kurallarının testi:  g++ -std=c++17 -Isrc testler/test_denetim.cpp && ./a.out
#include "mixer.h"
#include "control.h"
#include <cstdio>
#include <set>
static int bad = 0;
static void check(const char* name, bool ok) { printf("%-66s %s\n", name, ok ? "tamam" : "HATA"); bad += !ok; }
typedef std::wstring S;
struct Pc { // sahte Windows: iki rol, takılı cihazlar ve diskteki kayıt
    S def[2] = {L"kulaklik", L"kulaklik"}; std::set<S> here = {L"kulaklik", L"bt", L"kablo"}; OutputRecord disk; bool refuse = false; int writes = 0; bool storedFirst = false;
    DefaultGuard::Ops ops() {
        DefaultGuard::Ops o; o.get = [this](int r) { return def[r]; };
        o.set = [this](int r, const S& id) { if (!writes++) storedFirst = !disk.virt.empty(); if (refuse || !here.count(id)) return false; def[r] = id; return true; };
        o.store = [this](const OutputRecord& r) { disk = r; }; o.present = [this](const S& id) { return here.count(id) > 0; }; o.spare = [this](const S& no) { for (auto& d : here) if (d != no) return d; return S(); }; return o; }
};
int main() {
    { Pc p; DefaultGuard g(p.ops()); check("Acilinca ana cikis sanal aygita gecer", g.enter(L"kablo") && p.def[0] == L"kablo" && g.active()); check("Eski cikis degisiklikten once diske yazilir", p.storedFirst && p.disk.main == L"kulaklik");
      check("Iletisim cikisi da ana cikisla birlikte gecer", p.def[1] == L"kablo"); check("Kapaninca ikisi de geri gelir, kayit silinir", g.leave() && p.def[0] == L"kulaklik" && p.def[1] == L"kulaklik" && p.disk.virt.empty() && !g.active()); }
    { Pc p; p.def[1] = L"bt"; DefaultGuard g(p.ops()); g.enter(L"kablo"); check("Ayri secilmis iletisim cikisina dokunulmaz", p.def[1] == L"bt"); g.leave(); check("  kapaninca da yerinde", p.def[1] == L"bt"); }
    { Pc p; { DefaultGuard g(p.ops()); g.enter(L"kablo"); } DefaultGuard y(p.ops()); y.recall(p.disk); check("Cokmeden sonra yeni acilis geri alir", y.active() && y.leave() && p.def[0] == L"kulaklik" && p.disk.virt.empty()); }
    { Pc p; DefaultGuard g(p.ops()); g.enter(L"kablo"); p.here.erase(L"kulaklik"); g.leave(); check("Eski kulaklik takili degilse baska gercek cihaza doner", p.def[0] == L"bt"); }
    { Pc p; p.here = {L"kulaklik", L"kablo"}; DefaultGuard g(p.ops()); g.enter(L"kablo"); p.here.erase(L"kulaklik"); check("Donecek cihaz yoksa kayit saklanir", !g.leave() && p.disk.main == L"kulaklik"); p.here.insert(L"kulaklik"); DefaultGuard y(p.ops()); y.recall(p.disk); check("  cihaz gelince geri alinir", y.leave() && p.def[0] == L"kulaklik"); }
    { Pc p; DefaultGuard g(p.ops()); g.enter(L"kablo"); p.def[0] = L"bt"; check("Kullanici cikisi elle degistirdiyse fark edilir", g.lost()); g.leave(); check("  onun secimi kalir", p.def[0] == L"bt" && p.def[1] == L"kulaklik" && p.disk.virt.empty()); }
    { Pc p; p.refuse = true; DefaultGuard g(p.ops()); check("Windows izin vermezse hicbir sey degismez", !g.enter(L"kablo") && p.def[0] == L"kulaklik" && p.disk.virt.empty() && !g.active()); }
    { Pc p; p.def[0] = p.def[1] = L"kablo"; DefaultGuard g(p.ops()); check("Ana cikis zaten sanal aygitsa gercek cihaz kaydedilir", g.enter(L"kablo") && p.disk.main == L"bt"); }

    check("CABLE Input taninir", virtualScore(L"VB-Audio Virtual Cable", L"CABLE Input") > 0); check("Voicemeeter girisi taninir", virtualScore(L"VB-Audio Voicemeeter VAIO", L"Voicemeeter Input") > 0);
    check("CABLE, Voicemeeter'dan once gelir", virtualScore(L"VB-Audio Virtual Cable", L"CABLE Input") > virtualScore(L"VB-Audio Voicemeeter VAIO", L"Voicemeeter Input")); check("Voicemeeter'in ana girisi AUX'tan once gelir", virtualScore(L"VB-Audio Voicemeeter VAIO", L"VoiceMeeter Input") > virtualScore(L"VB-Audio Voicemeeter AUX VAIO", L"VoiceMeeter Aux Input"));
    check("Gercek kulakliklar sanal sayilmaz", !virtualScore(L"Realtek(R) Audio", L"Hoparlör") && !virtualScore(L"SteelSeries Arctis 7", L"Kulaklık") && !virtualScore(L"NVIDIA High Definition Audio", L"MAG27C6F"));

    { float d[BUSES] = {0, 0, 0, 0}, rel[BUSES] = {0, 35, 0, 0}; bool on[BUSES] = {true, true, false, false}; alignDelays(rel, on, d); check("A2 erken: yalnizca A2 gecikir", d[0] == 0 && d[1] == 35);
      rel[1] = -180; alignDelays(rel, on, d); check("A2 gec (Bluetooth): A1 gecikir", d[0] == 180 && d[1] == 0); on[2] = true; rel[2] = 20; alignDelays(rel, on, d); check("Ucuncu kulaklik digerlerinin ayarini korur", d[0] == 180 && d[1] == 0 && d[2] == 200); d[3] = 77; alignDelays(rel, on, d); check("Kapali cikisa dokunulmaz", d[3] == 77);
      rel[1] = -400; rel[2] = 400; alignDelays(rel, on, d); check("Gecikme 500 ms'yi gecmez", d[2] == 500); }

    check("Sahne adi temizlenir", cleanName(L"  Yayın: 1/2?  ") == L"Yayın 12"); check("Bos ad kabul edilmez", cleanName(L" ./ ").empty()); check("Windows'un ayirdigi adlar dosya olabilir", cleanName(L"con") == L"con_" && cleanName(L"LPT1") == L"LPT1_" && cleanName(L"Konser") == L"Konser"); check("Uzun ad kisalir", cleanName(S(80, L'a')).size() == 24);
    printf(bad ? "\n%d test basarisiz\n" : "\nButun testler gecti\n", bad); return bad;
}
