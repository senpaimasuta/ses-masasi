// Tam denetim, eşitleme ve sahne adlarının kuralları. Windows çağrısı içermez, testlerde sahte cihazlarla sınanır.
#pragma once
#include <algorithm>
#include <cwchar>
#include <functional>
#include <string>

// Tam denetim açıkken diskte duran kayıt: program çökerse bir sonraki açılış eski çıkışı buradan bulur
struct OutputRecord { std::wstring virt, main, comm; };

// Windows ana çıkışını sanal aygıta geçirir ve eski haline döndürür. Rol 0: ana çıkış, 1: iletişim çıkışı.
class DefaultGuard {
public:
    struct Ops {
        std::function<std::wstring(int)> get; std::function<bool(int, const std::wstring&)> set;
        std::function<void(const OutputRecord&)> store; // boş kayıt: sil
        std::function<bool(const std::wstring&)> present; std::function<std::wstring(const std::wstring&)> spare; // spare: verilen dışında gerçek bir çıkış
    };
    explicit DefaultGuard(Ops o) : op(std::move(o)) {}
    bool active() const { return !rec.virt.empty(); }
    const OutputRecord& record() const { return rec; }
    void recall(const OutputRecord& r) { rec = r; }
    bool enter(const std::wstring& virt) {
        if (active()) return true;
        OutputRecord r{virt, op.get(0), op.get(1)};
        if (r.main == virt) r.main = op.spare(virt);
        if (r.comm == virt) r.comm = r.main;
        op.store(r); rec = r; // önce kayıt, sonra değişiklik
        if (!op.set(0, virt)) { leave(); return false; }
        if (r.comm == r.main) op.set(1, virt); // ayrı bir iletişim cihazı seçilmişse ona dokunma
        return true;
    }
    bool lost() const { return active() && op.get(0) != rec.virt; } // kullanıcı ana çıkışı kendisi değiştirdi
    bool leave() { // yalnızca hâlâ sanal aygıtta olan roller geri alınır
        if (!active()) return true;
        bool ok = true;
        for (int role = 0; role < 2; role++) {
            if (op.get(role) != rec.virt) continue;
            const std::wstring& old = role ? rec.comm : rec.main;
            std::wstring to = !old.empty() && op.present(old) ? old : op.spare(rec.virt);
            if (to.empty() || !op.set(role, to)) ok = false;
        }
        if (ok) { rec = OutputRecord(); op.store(rec); }
        return ok;
    }
private:
    Ops op; OutputRecord rec;
};

inline std::wstring lowerAscii(std::wstring s) { for (auto& c : s) if (c >= L'A' && c <= L'Z') c += 32; return s; }

// Çıkış bir sanal ses aygıtıysa 0'dan büyük döner; büyük olan önce denenir
inline int virtualScore(const std::wstring& name, const std::wstring& kind) {
    std::wstring t = lowerAscii(name + L" " + kind); auto has = [&](const wchar_t* k) { return t.find(k) != std::wstring::npos; };
    if (has(L"cable input")) return 4;
    if (has(L"voicemeeter input")) return 3;
    if (has(L"voicemeeter")) return 2;
    return has(L"vb-audio") ? 1 : 0;
}
inline bool isVoicemeeter(const std::wstring& name, const std::wstring& kind) { return lowerAscii(name + L" " + kind).find(L"voicemeeter") != std::wstring::npos; }

// rel: her çıkışın istenen göreli gecikmesi (ms, eksi olabilir). En erken çıkış 0 alır, diğerleri ona göre kayar.
inline void alignDelays(const float* rel, const bool* on, float* delay, int n = 4) {
    float low = 1e9f; for (int i = 0; i < n; i++) if (on[i]) low = std::min(low, rel[i]);
    for (int i = 0; i < n; i++) if (on[i]) delay[i] = std::max(0.f, std::min(500.f, rel[i] - low));
}

// Sahne adı aynı zamanda dosya adıdır
inline std::wstring cleanName(const std::wstring& in) {
    std::wstring s; for (wchar_t c : in) if (c >= 32 && !wcschr(L"\\/:*?\"<>|", c)) s += c;
    auto junk = [](wchar_t c) { return c == L' ' || c == L'.'; };
    while (!s.empty() && junk(s[0])) s.erase(0, 1);
    if (s.size() > 24) s.resize(24);
    while (!s.empty() && junk(s.back())) s.pop_back();
    std::wstring l = lowerAscii(s); static const wchar_t* dev[] = {L"con", L"prn", L"aux", L"nul"};
    for (auto d : dev) if (l == d) return s + L"_";
    if (l.size() == 4 && (l.compare(0, 3, L"com") == 0 || l.compare(0, 3, L"lpt") == 0) && l[3] >= L'0' && l[3] <= L'9') return s + L"_";
    return s;
}
