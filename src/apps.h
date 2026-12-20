// Uygulama başına kanal: hangi sürecin sesi hangi satıra gider. Windows çağrısı içermez, testlerde sahte süreçlerle sınanır.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

struct Proc { unsigned pid, parent; uint64_t born; std::wstring exe; }; // born: başlama zamanı, 0 bilinmiyor; exe küçük harf

// app: her satır için yakalanacak süreçler. rest: satırı olmayan sesler. Windows yakalamayı alt süreçleriyle birlikte yapar.
struct CapturePlan { std::vector<std::vector<unsigned>> app; std::vector<unsigned> rest; bool any = false; std::wstring trapped; }; // trapped: bizi başlatan ve ses çalan uygulama

class ProcTree {
    std::map<unsigned, const Proc*> m;
public:
    explicit ProcTree(const std::vector<Proc>& v) { for (auto& p : v) m[p.pid] = &p; }
    const Proc* get(unsigned pid) const { auto i = m.find(pid); return i == m.end() ? nullptr : i->second; }
    const Proc* parent(const Proc* p) const { const Proc* q = p && p->parent ? get(p->parent) : nullptr; return q && q != p && !(q->born && p->born && q->born > p->born) ? q : nullptr; } // daha genç "ebeveyn": numara yeniden kullanılmış
    bool within(unsigned pid, unsigned root) const { const Proc* p = get(pid); for (int k = 0; k < 64 && p; k++, p = parent(p)) if (p->pid == root) return true; return pid == root; }
};

inline CapturePlan planCapture(const std::vector<Proc>& procs, unsigned self, const std::vector<unsigned>& sessions, const std::vector<std::wstring>& exes) {
    ProcTree t(procs); CapturePlan r; r.app.resize(exes.size()); std::vector<unsigned> claimed;
    for (size_t k = 0; k < exes.size(); k++) {
        if (exes[k].empty()) continue;
        for (auto& p : procs) { if (p.exe != exes[k] || p.pid == self) continue; const Proc* q = t.parent(&p); bool top = true; for (int d = 0; d < 64 && q; d++, q = t.parent(q)) if (q->exe == p.exe) top = false; if (top) r.app[k].push_back(p.pid); }
    }
    // Windows alt süreçleri de yakalar: bizi başlatan bir süreci yakalarsak kendi sesimiz geri döner. Öyle bir uygulamanın
    // yalnızca ses çalan alt süreçleri alınır. Çalan, bizi başlatan sürecin kendisiyse ayırma yapılmaz (explorer.exe yalnızca atlanır).
    bool wanted = false; for (auto& v : r.app) { std::vector<unsigned> w; for (unsigned root : v) if (!t.within(self, root)) w.push_back(root); else for (unsigned s : sessions) if (s && t.within(s, root) && !t.within(self, s)) w.push_back(s); wanted |= !v.empty(); v = w; }
    if (wanted) for (unsigned s : sessions) { const Proc* p = t.get(s); if (p && s != self && p->exe != L"explorer.exe" && t.within(self, s)) r.trapped = p->exe; }
    if (!r.trapped.empty()) { for (auto& v : r.app) v.clear(); return r; }
    for (auto& v : r.app) claimed.insert(claimed.end(), v.begin(), v.end());
    for (auto& v : r.app) v.erase(std::remove_if(v.begin(), v.end(), [&](unsigned pid) { for (unsigned c : claimed) if (c != pid && t.within(c, pid)) return true; return false; }), v.end()); // içinde başka satır olan üst süreç
    claimed.clear(); for (auto& v : r.app) claimed.insert(claimed.end(), v.begin(), v.end()); r.any = !claimed.empty(); if (!r.any) return r;
    std::vector<unsigned> cand;
    for (unsigned s : sessions) {
        if (!s || s == self || t.within(self, s) || std::find(cand.begin(), cand.end(), s) != cand.end()) continue;
        bool skip = false; for (unsigned c : claimed) skip |= t.within(s, c) || t.within(c, s); if (!skip) cand.push_back(s);
    }
    for (unsigned s : cand) { bool inside = false; for (unsigned o : cand) inside |= o != s && t.within(s, o); if (!inside) r.rest.push_back(s); }
    return r;
}

// Sesin asıl sahibi: WebView2 gibi yardımcı süreçler yerine onları açan uygulama
inline std::wstring ownerExe(const std::vector<Proc>& procs, unsigned pid) {
    ProcTree t(procs); const Proc* p = t.get(pid); for (int k = 0; k < 64 && p && p->exe == L"msedgewebview2.exe" && t.parent(p); k++) p = t.parent(p); return p ? p->exe : L"";
}

// Ana çıkışta duyulan en yüksek düzey, yakalananların toplamından belirgin biçimde yüksekse bir ses kayboluyordur
inline bool missing(float whole, float parts) { return whole > .003f + 2 * parts; }

// Aynı saatle akan birkaç yakalamayı tek akışta toplar (48 kHz stereo)
class Blend {
    struct In { std::vector<float> q; int64_t last = 0; }; std::map<unsigned, In> in; int64_t clock = 0; static const int64_t STALL = 60000000; // 60 ms susan akış beklenmez
public:
    void push(unsigned id, const float* d, int n, int64_t now) { In& i = in[id]; if (d) i.q.insert(i.q.end(), d, d + n * 2); else i.q.insert(i.q.end(), (size_t)n * 2, 0.f); i.last = now; }
    void drop(unsigned id) { in.erase(id); }
    int backlog() const { size_t m = 0; for (auto& i : in) m = std::max(m, i.second.q.size() / 2); return (int)m; }
    int pull(std::vector<float>& out, int64_t now) {
        if (!clock) clock = now; int n = -1, most = 0; for (auto& i : in) if (now - i.second.last < STALL) { int a = (int)i.second.q.size() / 2; n = n < 0 ? a : std::min(n, a); most = std::max(most, a); }
        if (n >= 0) n = std::max(n, most - 1920); // paket kaçıran akış diğerlerini 40 ms'den fazla bekletemez, eksiği sessizlikle dolar
        if (n < 0) { n = (int)((now - clock) * 48 / 1000000); if (n < 480) return 0; n = std::min(n, 4800); clock = now; } else if (n) clock = now;
        out.assign((size_t)n * 2, 0.f); if (!n) return 0;
        for (auto& i : in) { auto& q = i.second.q; size_t k = std::min(q.size(), out.size()); for (size_t j = 0; j < k; j++) out[j] += q[j]; q.erase(q.begin(), q.begin() + k); if (q.size() > 4800) q.erase(q.begin(), q.end() - 960); }
        return n;
    }
};
