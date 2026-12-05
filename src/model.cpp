// model.cpp - theme, monitors, layouts, settings
#include "app.h"
#include <shlobj.h>
#include <stdlib.h>

Theme g_theme;
Settings g_set;
vector<MonState> g_mons;
int g_curMon = 0;
HWND g_mainWnd = nullptr;
bool g_exiting = false;

int g_themeIdx = 0;
int g_lang = 0;

const ThemeDef kThemes[3] = {
    // 默认：米白纸感（参考色 #FAF6EC / #1C1915 / #176B93）
    {L"默认", CLR(255, 23, 107, 147), CLR(255, 255, 255, 255), CLR(255, 250, 246, 236), CLR(255, 244, 237, 221),
     CLR(255, 255, 253, 247), CLR(255, 241, 234, 218), CLR(255, 224, 215, 196), CLR(255, 28, 25, 21),
     CLR(255, 116, 111, 101), CLR(255, 18, 16, 12), true},
    // 白色：干净白 + 蓝（参考色 #F2F4F7 / #FFFFFF / #2B6CF6）
    {L"白色", CLR(255, 43, 108, 246), CLR(255, 255, 255, 255), CLR(255, 242, 244, 247), CLR(255, 250, 251, 253),
     CLR(255, 255, 255, 255), CLR(255, 233, 237, 242), CLR(255, 223, 228, 234), CLR(255, 20, 24, 31),
     CLR(255, 108, 116, 128), CLR(255, 12, 14, 18), true},
    // 黑色：暗夜金（参考色 #111A2C / #B8862C / #F0DEB4）
    {L"黑色", CLR(255, 184, 134, 44), CLR(255, 11, 13, 17), CLR(255, 15, 24, 38), CLR(255, 10, 16, 28),
     CLR(255, 21, 31, 46), CLR(255, 29, 41, 58), CLR(255, 43, 57, 76), CLR(255, 238, 232, 218),
     CLR(255, 154, 166, 182), CLR(255, 4, 6, 10), false},
};
const int kThemeCount = 3;

void ApplyTheme(int idx) {
    if (idx < 0 || idx >= kThemeCount) idx = 0;
    g_themeIdx = idx;
    const ThemeDef& d = kThemes[idx];
    g_theme.accent = d.accent;
    g_theme.onAccent = d.onAccent;
    g_theme.bg = d.bg;
    g_theme.bg2 = d.bg2;
    g_theme.card = d.card;
    g_theme.card2 = d.card2;
    g_theme.line = d.line;
    g_theme.text = d.text;
    g_theme.muted = d.muted;
    g_theme.scrim = d.scrim;
    g_theme.light = d.light;
    g_theme.ok = d.light ? CLR(255, 34, 160, 110) : CLR(255, 82, 210, 156);
    g_theme.warn = d.light ? CLR(255, 200, 125, 30) : CLR(255, 245, 176, 92);
}

// ---------------- monitors ----------------

static BOOL CALLBACK MonEnumProc(HMONITOR h, HDC, LPRECT, LPARAM lp) {
    vector<MonInfo>* out = (vector<MonInfo>*)lp;
    MONITORINFOEXW mi;
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(h, &mi)) return TRUE;

    MonInfo m;
    m.h = h;
    m.rc = mi.rcMonitor;
    m.work = mi.rcWork;
    m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    m.device = mi.szDevice;

    DISPLAY_DEVICEW dd;
    ZeroMemory(&dd, sizeof(dd));
    dd.cb = sizeof(dd);
    wstring adapter;
    for (DWORD i = 0; EnumDisplayDevicesW(mi.szDevice, i, &dd, 0); ++i) {
        if (i == 0) {
            adapter = dd.DeviceString;
        } else if (dd.DeviceString[0]) {
            m.friendly = dd.DeviceString;
            break;
        }
        ZeroMemory(&dd, sizeof(dd));
        dd.cb = sizeof(dd);
    }
    if (m.friendly.empty()) m.friendly = adapter;
    if (m.friendly.empty()) {
        wchar_t buf[64];
        wsprintfW(buf, T(L"显示器 %d", L"Display %d"), (int)out->size() + 1);
        m.friendly = buf;
    }
    out->push_back(m);
    return TRUE;
}

vector<MonInfo> EnumMonitorsNow() {
    vector<MonInfo> v;
    EnumDisplayMonitors(nullptr, nullptr, MonEnumProc, (LPARAM)&v);
    if (v.empty()) {
        MonInfo m;
        m.h = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        m.rc = MK(0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
        m.work = m.rc;
        m.primary = true;
        m.device = L"\\\\.\\DISPLAY1";
        m.friendly = T(L"主显示器", L"Primary display");
        v.push_back(m);
    }
    return v;
}

wstring MonDisplayName(const MonInfo& m) { return m.friendly; }

// ---------------- layouts ----------------

void InitCells(Layout& L) {
    L.cell.clear();
    L.cell.resize(L.rows * L.cols);
    for (int i = 0; i < L.rows * L.cols; i++) L.cell[i] = i;
    L.zones = L.rows * L.cols;
}

Layout GridLayout(const wstring& name, int cols, int rows) {
    Layout L;
    L.name = name;
    L.cols = cols;
    L.rows = rows;
    for (int i = 0; i < cols; i++) L.cw.push_back(1.0f / cols);
    for (int i = 0; i < rows; i++) L.ch.push_back(1.0f / rows);
    InitCells(L);
    return L;
}

void RenumberZones(Layout& L) {
    if ((int)L.cell.size() != L.rows * L.cols) InitCells(L);
    // order zones top-to-bottom, left-to-right so the numbering matches what you see
    std::map<int, std::pair<int, int>> first;  // id -> (row, col)
    for (int r = 0; r < L.rows; r++)
        for (int c = 0; c < L.cols; c++) {
            int id = L.cell[r * L.cols + c];
            std::map<int, std::pair<int, int>>::iterator it = first.find(id);
            if (it == first.end()) first[id] = std::make_pair(r, c);
        }
    std::vector<std::pair<int, int>> ids;  // (row, col) keyed by id
    vector<int> order;
    for (std::map<int, std::pair<int, int>>::iterator it = first.begin(); it != first.end(); ++it) {
        ids.push_back(it->second);
        order.push_back(it->first);
    }
    // sort indices by (row, col)
    vector<int> idx(order.size());
    for (size_t i = 0; i < idx.size(); i++) idx[i] = (int)i;
    std::sort(idx.begin(), idx.end(), [&](int a, int b) {
        if (ids[a].first != ids[b].first) return ids[a].first < ids[b].first;
        return ids[a].second < ids[b].second;
    });
    std::map<int, int> remap;
    for (size_t i = 0; i < idx.size(); i++) remap[order[idx[i]]] = (int)i;
    for (size_t i = 0; i < L.cell.size(); i++) L.cell[i] = remap[L.cell[i]];
    L.zones = (int)order.size();
}


// ---------- grid editing (FancyZones style: zones may span several cells) ----------
static void InsertColLine(Layout& L, int c, float frac) {
    if (frac < 0.05f) frac = 0.05f;
    if (frac > 0.95f) frac = 0.95f;
    float w = L.cw[c];
    L.cw[c] = w * frac;
    L.cw.insert(L.cw.begin() + c + 1, w * (1.0f - frac));
    vector<int> nc;
    nc.reserve(L.cell.size() + L.rows);
    for (int r = 0; r < L.rows; r++) {
        for (int cc = 0; cc < L.cols; cc++) {
            nc.push_back(L.cell[r * L.cols + cc]);
            if (cc == c) nc.push_back(L.cell[r * L.cols + cc]);
        }
    }
    L.cell = nc;
    L.cols++;
}

static void InsertRowLine(Layout& L, int r, float frac) {
    if (frac < 0.05f) frac = 0.05f;
    if (frac > 0.95f) frac = 0.95f;
    float h = L.ch[r];
    L.ch[r] = h * frac;
    L.ch.insert(L.ch.begin() + r + 1, h * (1.0f - frac));
    vector<int> nc;
    nc.reserve(L.cell.size() + L.cols);
    for (int rr = 0; rr < L.rows; rr++) {
        for (int c = 0; c < L.cols; c++) nc.push_back(L.cell[rr * L.cols + c]);
        if (rr == r)
            for (int c = 0; c < L.cols; c++) nc.push_back(L.cell[rr * L.cols + c]);
    }
    L.cell = nc;
    L.rows++;
}

static void Sums(const Layout& L, vector<float>& xs, vector<float>& ys) {
    xs.assign(L.cols + 1, 0);
    ys.assign(L.rows + 1, 0);
    float a = 0;
    for (int i = 0; i < L.cols; i++) {
        a += L.cw[i];
        xs[i + 1] = a;
    }
    a = 0;
    for (int i = 0; i < L.rows; i++) {
        a += L.ch[i];
        ys[i + 1] = a;
    }
}

static bool HitCell(const Layout& L, const RECT& mon, int px, int py, int& rr, int& cc) {
    int W = RW(mon), H = RH(mon);
    if (W <= 0 || H <= 0) return false;
    float x = (px - mon.left) / (float)W, y = (py - mon.top) / (float)H;
    if (x < 0 || x > 1 || y < 0 || y > 1) return false;
    vector<float> xs, ys;
    Sums(L, xs, ys);
    cc = L.cols - 1;
    for (int i = 0; i < L.cols; i++)
        if (x <= xs[i + 1]) {
            cc = i;
            break;
        }
    rr = L.rows - 1;
    for (int i = 0; i < L.rows; i++)
        if (y <= ys[i + 1]) {
            rr = i;
            break;
        }
    return true;
}

static bool ZoneBox(const Layout& L, int z, int& r0, int& r1, int& c0, int& c1) {
    r0 = 1 << 30;
    r1 = -1;
    c0 = 1 << 30;
    c1 = -1;
    for (int r = 0; r < L.rows; r++)
        for (int c = 0; c < L.cols; c++) {
            if (L.cell[r * L.cols + c] != z) continue;
            if (r < r0) r0 = r;
            if (r > r1) r1 = r;
            if (c < c0) c0 = c;
            if (c > c1) c1 = c;
        }
    return r1 >= 0;
}

// Shift+click: cut the zone under the pointer in two
bool SplitZoneAt(Layout& L, const RECT& mon, int px, int py) {
    NormalizeLayout(L);
    int r, c;
    if (!HitCell(L, mon, px, py, r, c)) return false;
    int z = L.cell[r * L.cols + c];
    int r0, r1, c0, c1;
    if (!ZoneBox(L, z, r0, r1, c0, c1)) return false;

    vector<float> xs, ys;
    Sums(L, xs, ys);
    int W = RW(mon), H = RH(mon);
    float fx = (px - mon.left) / (float)W, fy = (py - mon.top) / (float)H;

    bool canV = (c1 > c0), canH = (r1 > r0);
    bool doV;
    if (canV && canH) {
        float bestC = 1e9f, bestR = 1e9f;
        for (int k = c0; k < c1; k++) {
            float d = fabs(fx - xs[k + 1]);
            if (d < bestC) bestC = d;
        }
        for (int k = r0; k < r1; k++) {
            float d = fabs(fy - ys[k + 1]);
            if (d < bestR) bestR = d;
        }
        doV = bestC <= bestR;
    } else if (canV) {
        doV = true;
    } else if (canH) {
        doV = false;
    } else {
        float cw = (xs[c + 1] - xs[c]) * W, chh = (ys[r + 1] - ys[r]) * H;
        doV = cw >= chh;
    }

    if (doV) {
        int cut = -1;
        for (int k = c0; k < c1; k++) {
            float d = fabs(fx - xs[k + 1]);
            if (cut < 0 || d < fabs(fx - xs[cut + 1])) cut = k;
        }
        if (cut < 0) {  // single column: add a new line inside it first
            float rel = (fx - xs[c]) / (xs[c + 1] - xs[c]);
            InsertColLine(L, c, rel);
            cut = c;
        }
        int nz = L.zones;
        for (int rr = r0; rr <= r1; rr++)
            for (int cc = cut + 1; cc <= c1 + (cut >= c1 ? 1 : 0); cc++)
                if (cc < L.cols) L.cell[rr * L.cols + cc] = nz;
    } else {
        int cut = -1;
        for (int k = r0; k < r1; k++) {
            float d = fabs(fy - ys[k + 1]);
            if (cut < 0 || d < fabs(fy - ys[cut + 1])) cut = k;
        }
        if (cut < 0) {
            float rel = (fy - ys[r]) / (ys[r + 1] - ys[r]);
            InsertRowLine(L, r, rel);
            cut = r;
        }
        int nz = L.zones;
        for (int rr = cut + 1; rr <= r1 + (cut >= r1 ? 1 : 0); rr++)
            for (int cc = c0; cc <= c1; cc++)
                if (rr < L.rows) L.cell[rr * L.cols + cc] = nz;
    }
    RenumberZones(L);
    return true;
}

// Alt+click: merge the zone under the pointer with the neighbour nearest the pointer
bool MergeZoneAt(Layout& L, const RECT& mon, int px, int py) {
    NormalizeLayout(L);
    int r, c;
    if (!HitCell(L, mon, px, py, r, c)) return false;
    int z = L.cell[r * L.cols + c];
    if (L.zones <= 1) return false;

    vector<float> xs, ys;
    Sums(L, xs, ys);
    int W = RW(mon), H = RH(mon);
    float fx = (px - mon.left) / (float)W, fy = (py - mon.top) / (float)H;

    int bestR = -1, bestC = -1;
    float best = 1e9f;
    if (r > 0 && L.cell[(r - 1) * L.cols + c] != z) {
        float d = fabs(fy - ys[r]);
        if (d < best) {
            best = d;
            bestR = r - 1;
            bestC = c;
        }
    }
    if (r + 1 < L.rows && L.cell[(r + 1) * L.cols + c] != z) {
        float d = fabs(fy - ys[r + 1]);
        if (d < best) {
            best = d;
            bestR = r + 1;
            bestC = c;
        }
    }
    if (c > 0 && L.cell[r * L.cols + c - 1] != z) {
        float d = fabs(fx - xs[c]);
        if (d < best) {
            best = d;
            bestR = r;
            bestC = c - 1;
        }
    }
    if (c + 1 < L.cols && L.cell[r * L.cols + c + 1] != z) {
        float d = fabs(fx - xs[c + 1]);
        if (d < best) {
            best = d;
            bestR = r;
            bestC = c + 1;
        }
    }
    if (bestR < 0) return false;
    int nz = L.cell[bestR * L.cols + bestC];
    if (nz == z) return false;

    // the union of the two zones has to stay rectangular
    int ar0, ar1, ac0, ac1, br0, br1, bc0, bc1;
    ZoneBox(L, z, ar0, ar1, ac0, ac1);
    ZoneBox(L, nz, br0, br1, bc0, bc1);
    int r0 = std::min(ar0, br0), r1 = std::max(ar1, br1), c0 = std::min(ac0, bc0), c1 = std::max(ac1, bc1);
    for (int rr = r0; rr <= r1; rr++)
        for (int cc = c0; cc <= c1; cc++) {
            int id = L.cell[rr * L.cols + cc];
            if (id != z && id != nz) return false;
        }
    for (int rr = r0; rr <= r1; rr++)
        for (int cc = c0; cc <= c1; cc++) L.cell[rr * L.cols + cc] = std::min(z, nz);
    RenumberZones(L);
    return true;
}

bool ZoneFracRect(const Layout& L, int z, float& fx1, float& fy1, float& fx2, float& fy2) {
    int r0 = 1 << 30, r1 = -1, c0 = 1 << 30, c1 = -1;
    for (int r = 0; r < L.rows; r++)
        for (int c = 0; c < L.cols; c++) {
            if (L.cell[r * L.cols + c] != z) continue;
            if (r < r0) r0 = r;
            if (r > r1) r1 = r;
            if (c < c0) c0 = c;
            if (c > c1) c1 = c;
        }
    if (r1 < 0) return false;
    float ax = 0, ay = 0;
    for (int i = 0; i < c0; i++) ax += L.cw[i];
    fx1 = ax;
    for (int i = c0; i <= c1; i++) ax += L.cw[i];
    fx2 = ax;
    for (int i = 0; i < r0; i++) ay += L.ch[i];
    fy1 = ay;
    for (int i = r0; i <= r1; i++) ay += L.ch[i];
    fy2 = ay;
    return true;
}

vector<Layout> Presets() {
    vector<Layout> v;
    v.push_back(GridLayout(T(L"单区域 1×1", L"Single 1×1"), 1, 1));
    v.push_back(GridLayout(T(L"左右分屏 2×1", L"Side by side 2×1"), 2, 1));
    v.push_back(GridLayout(T(L"上下分屏 1×2", L"Stacked 1×2"), 1, 2));
    v.push_back(GridLayout(T(L"四宫格 2×2", L"Grid 2×2"), 2, 2));
    v.push_back(GridLayout(T(L"三列 3×1", L"Three columns 3×1"), 3, 1));
    v.push_back(GridLayout(T(L"三行 1×3", L"Three rows 1×3"), 1, 3));
    return v;
}

const Layout* FindCustom(int idx) {
    if (idx < 0 || idx >= (int)g_set.customs.size()) return nullptr;
    return &g_set.customs[idx];
}

void NormalizeLayout(Layout& L) {
    if (L.cols < 1) L.cols = 1;
    if (L.cols > 8) L.cols = 8;
    if (L.rows < 1) L.rows = 1;
    if (L.rows > 8) L.rows = 8;
    L.cw.resize(L.cols, 1.0f / L.cols);
    L.ch.resize(L.rows, 1.0f / L.rows);
    for (int i = 0; i < L.cols; i++)
        if (L.cw[i] < 0.05f) L.cw[i] = 0.05f;
    for (int i = 0; i < L.rows; i++)
        if (L.ch[i] < 0.05f) L.ch[i] = 0.05f;
    float s = 0;
    for (int i = 0; i < L.cols; i++) s += L.cw[i];
    if (s <= 0) s = 1;
    for (int i = 0; i < L.cols; i++) L.cw[i] /= s;
    s = 0;
    for (int i = 0; i < L.rows; i++) s += L.ch[i];
    if (s <= 0) s = 1;
    for (int i = 0; i < L.rows; i++) L.ch[i] /= s;
    if ((int)L.cell.size() != L.rows * L.cols) InitCells(L);
    RenumberZones(L);
}

vector<RECT> ZonesOf(const Layout& layout, const RECT& mon) {
    Layout L = layout;
    NormalizeLayout(L);
    vector<RECT> out;
    int W = RW(mon), H = RH(mon);
    vector<int> xs, ys;
    xs.push_back(0);
    ys.push_back(0);
    float acc = 0;
    for (int i = 0; i < L.cols; i++) {
        acc += L.cw[i];
        xs.push_back((int)lround(acc * W));
    }
    acc = 0;
    for (int i = 0; i < L.rows; i++) {
        acc += L.ch[i];
        ys.push_back((int)lround(acc * H));
    }
    xs[L.cols] = W;
    ys[L.rows] = H;
    for (int z = 0; z < L.zones; z++) {
        float fx1, fy1, fx2, fy2;
        if (!ZoneFracRect(L, z, fx1, fy1, fx2, fy2)) continue;
        out.push_back(MK(mon.left + (int)lround(fx1 * W), mon.top + (int)lround(fy1 * H),
                         mon.left + (int)lround(fx2 * W), mon.top + (int)lround(fy2 * H)));
    }
    return out;
}

wstring ZoneLabel(const Layout& layout, int idx) {
    Layout L = layout;
    NormalizeLayout(L);
    float fx1, fy1, fx2, fy2;
    if (!ZoneFracRect(L, idx, fx1, fy1, fx2, fy2)) return L"";
    wchar_t buf[64];
    wsprintfW(buf, L"%d%% × %d%%", (int)lround((fx2 - fx1) * 100), (int)lround((fy2 - fy1) * 100));
    return buf;
}

wstring ZoneIndexName(int idx) {
    wchar_t buf[32];
    wsprintfW(buf, T(L"区域 %d", L"Zone %d"), idx + 1);
    return buf;
}

// ---------------- settings ----------------

struct Ini {
    vector<std::pair<wstring, wstring>> kv;
    const wstring* Find(const wstring& k) const {
        for (size_t i = 0; i < kv.size(); i++)
            if (kv[i].first == k) return &kv[i].second;
        return nullptr;
    }
    wstring Get(const wstring& k, const wstring& def = L"") const {
        const wstring* p = Find(k);
        return p ? *p : def;
    }
    int GetI(const wstring& k, int def) const {
        const wstring* p = Find(k);
        if (!p) return def;
        return (int)wcstol(p->c_str(), nullptr, 10);
    }
    float GetF(const wstring& k, float def) const {
        const wstring* p = Find(k);
        if (!p) return def;
        return (float)_wtof(p->c_str());
    }
    void Set(const wstring& k, const wstring& v) {
        for (size_t i = 0; i < kv.size(); i++)
            if (kv[i].first == k) {
                kv[i].second = v;
                return;
            }
        kv.push_back(std::make_pair(k, v));
    }
    void SetI(const wstring& k, int v) {
        wchar_t b[32];
        wsprintfW(b, L"%d", v);
        Set(k, b);
    }
};

wstring SettingsPath() {
    wchar_t dir[MAX_PATH];
    dir[0] = 0;
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, dir))) return L"settings.ini";
    wstring d = wstring(dir) + L"\\ZoneFull";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\settings.ini";
}

static wstring JoinInts(const vector<int>& v) {
    wstring s;
    for (size_t i = 0; i < v.size(); i++) {
        wchar_t b[16];
        wsprintfW(b, L"%d", v[i]);
        if (i) s += L",";
        s += b;
    }
    return s;
}

static vector<int> SplitInts(const wstring& s) {
    vector<int> v;
    const wchar_t* p = s.c_str();
    while (*p) {
        while (*p == L',' || *p == L' ') p++;
        if (!*p) break;
        wchar_t* end = nullptr;
        long n = wcstol(p, &end, 10);
        if (end == p) break;
        v.push_back((int)n);
        p = end;
    }
    return v;
}

static wstring JoinFloats(const vector<float>& v) {
    wstring s;
    for (size_t i = 0; i < v.size(); i++) {
        wchar_t b[32];
        _snwprintf_s(b, 32, _TRUNCATE, L"%.4f", v[i]);  // wsprintf has no float support
        if (i) s += L",";
        s += b;
    }
    return s;
}

static vector<float> SplitFloats(const wstring& s) {
    vector<float> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t p = s.find(L',', start);
        if (p == wstring::npos) p = s.size();
        wstring piece = s.substr(start, p - start);
        if (!piece.empty()) out.push_back((float)_wtof(piece.c_str()));
        if (p == s.size()) break;
        start = p + 1;
    }
    return out;
}

void LoadSettings() {
    ApplyTheme(g_set.theme);
    wstring path = SettingsPath();
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 1024 * 256) {
        fclose(f);
        return;
    }
    vector<char> raw(sz + 1, 0);
    fread(raw.data(), 1, sz, f);
    fclose(f);

    int off = 0;
    if (sz > 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB) off = 3;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, raw.data() + off, (int)strlen(raw.data() + off), nullptr, 0);
    wstring text(wlen, 0);
    MultiByteToWideChar(CP_UTF8, 0, raw.data() + off, (int)strlen(raw.data() + off), &text[0], wlen);

    Ini ini;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find(L'\n', pos);
        if (nl == wstring::npos) nl = text.size();
        wstring line = text.substr(pos, nl - pos);
        pos = nl + 1;
        while (!line.empty() && (line[line.size() - 1] == L'\r' || line[line.size() - 1] == L' ')) line.erase(line.size() - 1);
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;
        size_t eq = line.find(L'=');
        if (eq == wstring::npos) continue;
        ini.Set(line.substr(0, eq), line.substr(eq + 1));
    }

    g_set.theme = ini.GetI(L"theme", 1);
    g_set.lang = ini.GetI(L"lang", 0);
    if (g_set.lang < 0 || g_set.lang > 1) g_set.lang = 0;
    if (g_set.theme < 0 || g_set.theme >= kThemeCount) g_set.theme = 0;
    g_set.confineMaximize = ini.GetI(L"confineMaximize", 0) != 0;
    g_set.enabled = ini.GetI(L"enabled", 1) != 0;
    g_set.showOverlay = ini.GetI(L"showOverlay", 1) != 0;
    g_set.coverTaskbar = ini.GetI(L"coverTaskbar", 1) != 0;
    g_set.snapOnDrop = ini.GetI(L"snapOnDrop", 0) != 0;
    g_set.trayIcon = ini.GetI(L"trayIcon", 1) != 0;
    g_set.autostart = ini.GetI(L"autostart", 0) != 0;
    g_set.startMinimized = ini.GetI(L"startMinimized", 0) != 0;
    g_set.snapMods = (UINT)ini.GetI(L"snapMods", MOD_CONTROL | MOD_ALT);
    if (g_set.snapMods < 1 || g_set.snapMods > 7) g_set.snapMods = MOD_CONTROL | MOD_ALT;
    g_set.hkShowMods = (UINT)ini.GetI(L"hkShowMods", MOD_CONTROL | MOD_ALT);
    g_set.hkShowVk = (UINT)ini.GetI(L"hkShowVk", 'Z');
    g_set.hkRelMods = (UINT)ini.GetI(L"hkRelMods", MOD_CONTROL | MOD_ALT);
    g_set.hkRelVk = (UINT)ini.GetI(L"hkRelVk", 'F');
    g_set.hkTogMods = (UINT)ini.GetI(L"hkTogMods", MOD_CONTROL | MOD_ALT);
    g_set.hkTogVk = (UINT)ini.GetI(L"hkTogVk", 'E');
    int wl = ini.GetI(L"win.l", -1);
    if (wl > -10000) {
        g_set.winRect = MK(ini.GetI(L"win.l", 200), ini.GetI(L"win.t", 120), ini.GetI(L"win.r", 840), ini.GetI(L"win.b", 900));
    }

    // saved custom layouts (the library all monitors pick from)
    int customCount = ini.GetI(L"custom.count", 0);
    if (customCount > 99) customCount = 99;
    for (int i = 0; i < customCount; i++) {
        wstring pre = L"custom" + std::to_wstring(i) + L".";
        Layout L;
        L.name = ini.Get(pre + L"name");
        L.custom = true;
        L.cols = ini.GetI(pre + L"cols", 2);
        L.rows = ini.GetI(pre + L"rows", 2);
        L.cw = SplitFloats(ini.Get(pre + L"cw"));
        L.ch = SplitFloats(ini.Get(pre + L"ch"));
        L.cell = SplitInts(ini.Get(pre + L"cell"));
        if (L.name.empty()) L.name = T(L"自定义布局", L"Custom layout");
        NormalizeLayout(L);
        g_set.customs.push_back(L);
    }

    int cnt = ini.GetI(L"mon.count", 0);
    for (int i = 0; i < cnt; i++) {
        wchar_t pre[32];
        wsprintfW(pre, L"mon%d.", i);
        wstring p = pre;
        wstring dev = ini.Get(p + L"device");
        if (dev.empty()) continue;
        MonPref mp;
        mp.preset = ini.GetI(p + L"preset", 3);
        mp.customIdx = ini.GetI(p + L"custom", 0);
        // very old files kept one custom layout per monitor: fold it into the library
        int legacyCols = ini.GetI(p + L"ccols", 0);
        if (legacyCols > 0) {
            Layout L;
            L.name = T(L"自定义布局", L"Custom layout");
            L.custom = true;
            L.cols = legacyCols;
            L.rows = ini.GetI(p + L"crows", 2);
            L.cw = SplitFloats(ini.Get(p + L"cw"));
            L.ch = SplitFloats(ini.Get(p + L"ch"));
            L.cell = SplitInts(ini.Get(p + L"cell"));
            NormalizeLayout(L);
            g_set.customs.push_back(L);
            mp.preset = -1;
            mp.customIdx = (int)g_set.customs.size() - 1;
        }
        g_set.mons[dev] = mp;
    }

    g_set.autostart = IsAutostartOn();
}

void SaveSettings() {
    Ini ini;
    ini.SetI(L"theme", g_themeIdx);
    ini.SetI(L"lang", g_lang);
    ini.SetI(L"confineMaximize", g_set.confineMaximize ? 1 : 0);
    ini.SetI(L"enabled", g_set.enabled ? 1 : 0);
    ini.SetI(L"showOverlay", g_set.showOverlay ? 1 : 0);
    ini.SetI(L"coverTaskbar", g_set.coverTaskbar ? 1 : 0);
    ini.SetI(L"snapOnDrop", g_set.snapOnDrop ? 1 : 0);
    ini.SetI(L"trayIcon", g_set.trayIcon ? 1 : 0);
    ini.SetI(L"autostart", g_set.autostart ? 1 : 0);
    ini.SetI(L"startMinimized", g_set.startMinimized ? 1 : 0);
    ini.SetI(L"snapMods", (int)g_set.snapMods);
    ini.SetI(L"hkShowMods", (int)g_set.hkShowMods);
    ini.SetI(L"hkShowVk", (int)g_set.hkShowVk);
    ini.SetI(L"hkRelMods", (int)g_set.hkRelMods);
    ini.SetI(L"hkRelVk", (int)g_set.hkRelVk);
    ini.SetI(L"hkTogMods", (int)g_set.hkTogMods);
    ini.SetI(L"hkTogVk", (int)g_set.hkTogVk);
    ini.SetI(L"win.l", g_set.winRect.left);
    ini.SetI(L"win.t", g_set.winRect.top);
    ini.SetI(L"win.r", g_set.winRect.right);
    ini.SetI(L"win.b", g_set.winRect.bottom);

    int i = 0;
    ini.SetI(L"custom.count", (int)g_set.customs.size());
    for (size_t i = 0; i < g_set.customs.size(); i++) {
        const Layout& L = g_set.customs[i];
        wstring pre = L"custom" + std::to_wstring(i) + L".";
        ini.Set(pre + L"name", L.name);
        ini.SetI(pre + L"cols", L.cols);
        ini.SetI(pre + L"rows", L.rows);
        ini.Set(pre + L"cw", JoinFloats(L.cw));
        ini.Set(pre + L"ch", JoinFloats(L.ch));
        ini.Set(pre + L"cell", JoinInts(L.cell));
    }

    for (map<wstring, MonPref>::iterator it = g_set.mons.begin(); it != g_set.mons.end(); ++it) {
        wchar_t pre[32];
        wsprintfW(pre, L"mon%d.", i);
        wstring p = pre;
        ini.Set(p + L"device", it->first);
        ini.SetI(p + L"preset", it->second.preset);
        ini.SetI(p + L"custom", it->second.customIdx);
        i++;
    }
    ini.SetI(L"mon.count", i);

    wstring text;
    for (size_t k = 0; k < ini.kv.size(); k++) {
        text += ini.kv[k].first;
        text += L"=";
        text += ini.kv[k].second;
        text += L"\r\n";
    }
    int len = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    vector<char> buf(len);
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), buf.data(), len, nullptr, nullptr);

    wstring path = SettingsPath();
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
        const char bom[3] = {(char)0xEF, (char)0xBB, (char)0xBF};
        fwrite(bom, 1, 3, f);
        fwrite(buf.data(), 1, buf.size(), f);
        fclose(f);
    }
}

static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool IsAutostartOn() {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
    wchar_t buf[1024];
    DWORD sz = sizeof(buf);
    DWORD type = 0;
    bool on = RegQueryValueExW(k, L"ZoneFull", nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS;
    RegCloseKey(k);
    return on;
}

void ApplyAutostart(bool on) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_WRITE, &k) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        wstring cmd = L"\"" + wstring(exe) + L"\" --tray";
        RegSetValueExW(k, L"ZoneFull", 0, REG_SZ, (const BYTE*)cmd.c_str(),
                       (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, L"ZoneFull");
    }
    RegCloseKey(k);
    g_set.autostart = on;
}

// ---------------- app state ----------------

MonState* MonByHmon(HMONITOR h) {
    for (size_t i = 0; i < g_mons.size(); i++)
        if (g_mons[i].info.h == h) return &g_mons[i];
    return nullptr;
}

MonState* MonByPoint(POINT p) {
    HMONITOR h = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    return MonByHmon(h);
}

void RebuildMonitorStates() {
    vector<MonInfo> ms = EnumMonitorsNow();
    vector<MonState> out;
    vector<Layout> presets = Presets();
    for (size_t i = 0; i < ms.size(); i++) {
        MonState st;
        st.info = ms[i];
        if (g_set.mons.find(ms[i].device) == g_set.mons.end()) g_set.mons[ms[i].device] = MonPref();
        MonPref& mp = g_set.mons[ms[i].device];
        if (mp.preset < 0 || mp.preset >= (int)presets.size()) {
            const Layout* cu = FindCustom(mp.customIdx);
            st.layout = cu ? *cu : presets[3];
        } else {
            st.layout = presets[mp.preset];
        }
        NormalizeLayout(st.layout);
        st.zones = ZonesOf(st.layout, ms[i].rc);
        out.push_back(st);
    }
    g_mons = out;
    // disambiguate identical monitor names
    for (size_t i = 0; i < g_mons.size(); i++) {
        int same = 0;
        for (size_t k = 0; k < g_mons.size(); k++)
            if (g_mons[k].info.friendly == g_mons[i].info.friendly) same++;
        if (same > 1) {
            wchar_t buf[64];
            wsprintfW(buf, T(L"显示器 %d", L"Display %d"), (int)i + 1);
            g_mons[i].info.friendly = buf;
        }
    }
    if (g_curMon >= (int)g_mons.size()) g_curMon = (int)g_mons.size() - 1;
    if (g_curMon < 0) g_curMon = 0;
}
