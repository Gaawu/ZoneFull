// ui.cpp - main window, zone canvas, layout dropdown, layout editor
#include "app.h"

using namespace Gdiplus;

namespace ui {
namespace {

// ---------------- widget model ----------------
enum { WK_LABEL = 0, WK_BTN, WK_SEG, WK_TOGGLE, WK_DROP, WK_TAB, WK_CANVAS, WK_PILL, WK_SWATCH };

enum {
    ID_SEG_ON = 1,
    ID_SEG_OFF,
    ID_BTN_EDIT,
    ID_DROP_LAYOUT,
    ID_TOG_SHOWZONE,
    ID_TOG_COVERTB,
    ID_TOG_SNAP,
    ID_TOG_TRAY,
    ID_TOG_AUTOEN,
    ID_TOG_AUTOSTART,
    ID_TOG_STARTMIN,
    ID_TOG_MAXIMIZE,
    ID_BTN_KEYS,
    ID_BTN_ELEVATE,
    ID_BTN_LANG,
    ID_BTN_MIN,
    ID_BTN_CLOSE,
    ID_SW0 = 20,
    ID_DD_SNAPMOD = 30,
    ID_TAB0 = 200
};

enum { WK_EDITOR_BASE = 500 };
enum {
    ED_COL_MINUS = 501,
    ED_COL_PLUS,
    ED_ROW_MINUS,
    ED_ROW_PLUS,
    ED_RESET,
    ED_CANCEL,
    ED_APPLY,
    ED_CLOSE,
    ED_DELETE,
    ED_NAME
};

struct Wdg {
    int kind;
    int id;
    R4 r;
    wstring label;
    bool on;
    int value;
    Wdg() : kind(WK_LABEL), id(0), on(false), value(0) {}
};

HWND s_wnd = nullptr;
vector<Wdg> s_w;
int s_hover = -1;
int s_press = -1;
int s_hoverZone = -1;
int s_selZone = -1;
float s_sc = 1.0f;
R4 s_dragArea;
R4 s_canvasBox;
R4 s_fit;
R4 s_resBox;
R4 s_statusBox;
bool s_trackingLeave = false;

void EnsureOnScreen() {
    if (!s_wnd) return;
    RECT r;
    GetWindowRect(s_wnd, &r);
    POINT c = RCen(r);
    if (MonitorFromPoint(c, MONITOR_DEFAULTTONULL) != nullptr) return;
    MONITORINFO mi;
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    int w = RW(r), h = RH(r);
    int aw = RW(mi.rcWork), ah = RH(mi.rcWork);
    if (w > aw) w = aw;
    if (h > ah) h = ah;
    int x = mi.rcWork.left + (aw - w) / 2;
    int y = mi.rcWork.top + (ah - h) / 2;
    SetWindowPos(s_wnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

// dropdown
HWND s_ddWnd = nullptr;
HWND s_ddOwner = nullptr;
int s_ddOwnerId = 0;
vector<wstring> s_ddItems;
int s_ddSel = 0;
int s_ddHover = -1;
int s_ddScroll = 0;
float s_ddItemH = 34;
int s_ddVisible = 8;
R4 s_ddRect;
float s_ddSc = 1;

// editor
HWND s_ed = nullptr;
Layout s_edL;
vector<Wdg> s_ew;
R4 s_edFit, s_edCard;
int s_edDrag = -1;
RECT s_edMon;
float s_edSc = 1;
int s_edHover = -1;
int s_edPress = -1;
int s_edCustomIdx = -1;   // -1: editing a fresh copy of a preset
R4 s_edNameBox;
HWND s_edName = nullptr;
HBRUSH s_edBrush = nullptr;
DWORD s_edBrushColor = 0;

// hotkeys window
HWND s_hk = nullptr;
R4 s_hkClose;
R4 s_hkBtn;
HWND s_cap = nullptr;
int s_capAction = 0;
wstring s_capMsg;
R4 s_capBox;
void OpenCapture(int action);

// ---------------- helpers ----------------
inline BYTE AddC(BYTE c, int d) {
    int v = (int)c + d;
    if (v < 0) v = 0;
    return (BYTE)(v > 255 ? 255 : v);
}

inline DWORD Light(DWORD c, int d) {
    return CLR(CA(c), AddC(CR(c), d), AddC(CG(c), d), AddC(CB(c), d));
}

inline DWORD Hover(DWORD c) { return g_theme.light ? Light(c, -12) : Light(c, 14); }

float Sc(float v) { return v * s_sc; }
R4 Inset(const R4& r, float d) { return R4(r.x + d, r.y + d, r.w - 2 * d, r.h - 2 * d); }

wstring ModLabel(UINT m) {
    wstring s;
    if (m & MOD_CONTROL) s += L"Ctrl + ";
    if (m & MOD_ALT) s += L"Alt + ";
    if (m & MOD_SHIFT) s += L"Shift + ";
    s += L"1~9";
    return s;
}

wstring PxLabel(int w, int h) {
    wchar_t b[64];
    wsprintfW(b, L"%d × %d", w, h);
    return b;
}

R4 ComputeFit(const R4& box, int mw, int mh) {
    float aspect = mh > 0 ? (float)mw / (float)mh : 1.777f;
    float w = box.w, h = w / aspect;
    if (h > box.h) {
        h = box.h;
        w = h * aspect;
    }
    return R4(box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h);
}

void AddW(int kind, int id, R4 r, const wstring& label = L"", bool on = false, int value = 0) {
    Wdg w;
    w.kind = kind;
    w.id = id;
    w.r = r;
    w.label = label;
    w.on = on;
    w.value = value;
    s_w.push_back(w);
}

MonState* CurMon() {
    if (g_curMon >= 0 && g_curMon < (int)g_mons.size()) return &g_mons[g_curMon];
    return nullptr;
}

int CurPreset() {
    MonState* ms = CurMon();
    if (!ms) return 3;
    map<wstring, MonPref>::iterator it = g_set.mons.find(ms->info.device);
    if (it == g_set.mons.end()) return 3;
    int p = it->second.preset;
    if (p < 0 || p >= (int)Presets().size()) p = 3;
    return p;
}

// dropdown rows: presets, then saved layouts, then "new"
int CurLayoutSel(MonState* ms) {
    if (!ms) return 3;
    MonPref& mp = g_set.mons[ms->info.device];
    int nPreset = (int)Presets().size();
    if (mp.preset < 0 || mp.preset >= nPreset) return nPreset + std::min((int)g_set.customs.size() - 1, std::max(0, mp.customIdx));
    return mp.preset;
}

vector<wstring> LayoutItems() {
    vector<wstring> items;
    vector<Layout> ps = Presets();
    for (size_t i = 0; i < ps.size(); i++) items.push_back(ps[i].name);
    for (size_t i = 0; i < g_set.customs.size(); i++) items.push_back(L"· " + g_set.customs[i].name);
    items.push_back(T(L"＋ 新建自定义布局", L"+ New custom layout"));
    return items;
}

wstring UniqueLayoutName() {
    wstring base = T(L"自定义布局", L"Custom layout");
    for (int n = 1;; n++) {
        wchar_t buf[64];
        wsprintfW(buf, L"%s %d", base.c_str(), n);
        bool taken = false;
        for (size_t i = 0; i < g_set.customs.size(); i++)
            if (g_set.customs[i].name == buf) taken = true;
        if (!taken) return buf;
    }
}

void SelectLayout(int sel, bool openEditor) {
    MonState* ms = CurMon();
    if (!ms) return;
    int nPreset = (int)Presets().size();
    int nCustom = (int)g_set.customs.size();
    MonPref& mp = g_set.mons[ms->info.device];
    if (sel < nPreset) {
        mp.preset = sel;
    } else if (sel < nPreset + nCustom) {
        mp.preset = -1;
        mp.customIdx = sel - nPreset;
    } else {
        // create a copy of what is on screen right now
        Layout L = ms->layout;
        L.custom = true;
        L.name = UniqueLayoutName();
        g_set.customs.push_back(L);
        mp.preset = -1;
        mp.customIdx = (int)g_set.customs.size() - 1;
        openEditor = true;
    }
    RebuildMonitorStates();
    SaveSettings();
    if (openEditor) OpenEditor();
}

// ---------------- drawing ----------------
void DrawToggle(Graphics& g, const R4& r, const wstring& label, bool on, bool hover, bool enabled) {
    DWORD tc = enabled ? g_theme.text : g_theme.muted;
    DrawStr(g, label, r.x, r.y, r.w - Sc(52), r.h, Sc(13), tc, 0, false);
    float sw = Sc(44), sh = Sc(24);
    R4 box(r.x + r.w - sw, r.y + (r.h - sh) / 2, sw, sh);
    DWORD bgc = on ? g_theme.accent : Light(g_theme.line, 4);
    if (hover) bgc = on ? Light(g_theme.accent, 14) : Hover(g_theme.line);
    FillRound(g, box, sh / 2, bgc);
    float kn = sh - Sc(6);
    float kx = on ? box.x + box.w - kn - Sc(3) : box.x + Sc(3);
    DWORD knob = on ? g_theme.onAccent : (g_theme.light ? CLR(255, 255, 255, 255) : CLR(255, 220, 216, 232));
    FillRound(g, R4(kx, box.y + Sc(3), kn, kn), kn / 2, knob);
}

void DrawButton(Graphics& g, const R4& r, const wstring& label, bool hover, bool press, bool primary) {
    DWORD bgc = primary ? g_theme.accent : g_theme.card2;
    if (hover)
        bgc = primary ? Light(g_theme.accent, 18) : Hover(g_theme.card2);
    if (press) bgc = primary ? g_theme.accent : g_theme.line;
    FillRound(g, r, Sc(10), bgc);
    DrawStr(g, label, r.x, r.y, r.w, r.h, Sc(13), primary ? g_theme.onAccent : g_theme.text, 1, primary);
}

void DrawSeg(Graphics& g, const Wdg& a, const Wdg& b) {
    R4 box(a.r.x, a.r.y, a.r.w + b.r.w, a.r.h);
    FillRound(g, box, Sc(11), g_theme.card);
    const Wdg* items[2] = {&a, &b};
    for (int i = 0; i < 2; i++) {
        const Wdg& w = *items[i];
        bool act = w.on;
        if (act) FillRound(g, w.r, Sc(9), g_theme.accent);
        DrawStr(g, w.label, w.r.x, w.r.y, w.r.w, w.r.h, Sc(13),
                act ? g_theme.onAccent : (s_hover == w.id ? g_theme.text : g_theme.muted), 1, act);
    }
}

void DrawSwatch(Graphics& g, const R4& r, int idx, bool active, bool hover) {
    float d = r.w;
    float pad = hover ? 0.0f : 2.0f;
    R4 c(r.x + pad, r.y + pad, d - pad * 2, d - pad * 2);
    FillRound(g, c, c.w / 2, kThemes[idx].bg);
    float rw = active ? 2.4f : 2.0f;
    float inset = d * 0.14f;
    StrokeRound(g, R4(r.x + inset, r.y + inset, d - inset * 2, d - inset * 2), (d - inset * 2) / 2,
                kThemes[idx].accent, rw);
    if (active) {
        StrokeRound(g, R4(r.x + 0.5f, r.y + 0.5f, d - 1, d - 1), d / 2, g_theme.text, 2.0f);
        float k = d * 0.42f;
        float cx = r.x + d / 2, cy = r.y + d / 2;
        Pen pen(kThemes[idx].accent, 2.2f);
        g.DrawLine(&pen, cx - k * 0.5f, cy, cx - k * 0.1f, cy + k * 0.45f);
        g.DrawLine(&pen, cx - k * 0.1f, cy + k * 0.45f, cx + k * 0.55f, cy - k * 0.45f);
    } else {
        StrokeRound(g, R4(r.x + 0.5f, r.y + 0.5f, d - 1, d - 1), d / 2, GC(g_theme.line, 220), 1.0f);
    }
}

void DrawPill(Graphics& g, const R4& r, bool on) {
    FillRound(g, r, r.h / 2, g_theme.card);
    float d = Sc(7);
    FillRound(g, R4(r.x + Sc(14), r.y + (r.h - d) / 2, d, d), d / 2, on ? g_theme.ok : g_theme.muted);
    DrawStr(g, on ? T(L"运行中", L"Running") : T(L"已暂停", L"Paused"), r.x + Sc(26), r.y, r.w - Sc(36), r.h, Sc(12),
            on ? g_theme.text : g_theme.muted, 0, false);
}

void DrawTabs(Graphics& g, float W, float pad) {
    for (size_t i = 0; i < s_w.size(); i++) {
        if (s_w[i].kind != WK_TAB) continue;
        const Wdg& t = s_w[i];
        if (t.on) {
            FillRound(g, t.r, Sc(9), g_theme.card);
            FillRound(g, R4(t.r.x + Sc(12), t.r.y + t.r.h - Sc(2), t.r.w - Sc(24), Sc(2)), 1.0f, g_theme.accent);
        }
        DrawStr(g, t.label, t.r.x + Sc(8), t.r.y, t.r.w - Sc(16), t.r.h - Sc(4), Sc(12.5),
                t.on ? g_theme.text : (s_hover == t.id ? g_theme.text : g_theme.muted), 1, t.on);
    }
}

void DrawDrop(Graphics& g, const Wdg& w) {
    bool hov = (s_hover == w.id);
    FillRound(g, w.r, Sc(10), hov ? Light(g_theme.card2, 10) : g_theme.card2);
    DrawStr(g, w.label, w.r.x + Sc(14), w.r.y, w.r.w - Sc(44), w.r.h, Sc(13), g_theme.text, 0, false);
    float cx = w.r.x + w.r.w - Sc(18), cy = w.r.y + w.r.h / 2;
    Pen pen(GC(g_theme.muted), 1.6f);
    g.DrawLine(&pen, cx - Sc(4), cy - Sc(2), cx, cy + Sc(2.5f));
    g.DrawLine(&pen, cx, cy + Sc(2.5f), cx + Sc(4), cy - Sc(2));
}

void DrawCanvas(Graphics& g) {
    FillRound(g, s_canvasBox, Sc(16), g_theme.card);
    if (g_theme.light) StrokeRound(g, s_canvasBox, Sc(16), g_theme.line, 1.0f);
    MonState* ms = CurMon();
    if (!ms) {
        DrawStr(g, T(L"未检测到显示器", L"No display detected"), s_canvasBox.x, s_canvasBox.y, s_canvasBox.w, s_canvasBox.h, Sc(13),
                g_theme.muted, 1, false);
        return;
    }
    const RECT& rc = ms->info.rc;
    int mw = RW(rc), mh = RH(rc);
    FillRound(g, s_fit, Sc(8), g_theme.bg2);

    float rad = Sc(8);

    for (int i = 0; i < (int)ms->zones.size(); i++) {
        const RECT& zr = ms->zones[i];
        float x1 = s_fit.x + (zr.left - rc.left) * s_fit.w / (float)mw;
        float y1 = s_fit.y + (zr.top - rc.top) * s_fit.h / (float)mh;
        float x2 = s_fit.x + (zr.right - rc.left) * s_fit.w / (float)mw;
        float y2 = s_fit.y + (zr.bottom - rc.top) * s_fit.h / (float)mh;
        R4 rz(x1 + 0.5f, y1 + 0.5f, x2 - x1 - 1.0f, y2 - y1 - 1.0f);

        bool hov = (s_hoverZone == i);
        bool sel = (s_selZone == i);
        bool dark = !g_theme.light;
        DWORD fc = dark ? CLR(255, 238, 226, 196) : g_theme.accent;
        BYTE fill = dark ? (BYTE)(sel ? 24 : (hov ? 17 : 9)) : (BYTE)(sel ? 70 : (hov ? 46 : 26));
        FillRound(g, rz, rad, GC(fc, fill));
        StrokeRound(g, rz, rad, GC(g_theme.accent, sel ? 240 : (hov ? 200 : 130)), sel ? 2.0f : 1.0f);

        bool tiny = rz.w < Sc(86) || rz.h < Sc(62);
        if (tiny) {
            wchar_t num[8];
            wsprintfW(num, L"%d", i + 1);
            DrawStr(g, num, rz.x, rz.y + rz.h / 2 - Sc(11), rz.w, Sc(22), Sc(13),
                    GC(g_theme.accent, 235), 1, true);
        } else {
            wchar_t num[8];
            wsprintfW(num, L"%d", i + 1);
            float l1 = Sc(20), l2 = Sc(15), l3 = Sc(14);
            float top = rz.y + (rz.h - (l1 + l2 + l3)) / 2;
            DrawStr(g, num, rz.x, top, rz.w, l1, Sc(15), GC(g_theme.accent, 235), 1, true);
            DrawStr(g, PxLabel(RW(zr), RH(zr)), rz.x, top + l1, rz.w, l2, Sc(11), GC(g_theme.text, 210), 1, false);
            DrawStr(g, ZoneLabel(ms->layout, i), rz.x, top + l1 + l2, rz.w, l3, Sc(10), g_theme.muted, 1, false);
        }
    }
    StrokeRound(g, s_fit, Sc(8), g_theme.line, 1.0f);

    wchar_t buf[128];
    wsprintfW(buf, L"%d × %d   ·   %s", mw, mh, ms->info.friendly.c_str());
    DrawStr(g, buf, s_resBox.x, s_resBox.y, s_resBox.w, s_resBox.h, Sc(11.5), g_theme.muted, 1, false);
}

void PaintMain(Graphics& g, float W, float H) {
    LinearGradientBrush bg(Rect(0, 0, (int)W, (int)H), GC(g_theme.bg2), GC(g_theme.bg),
                           LinearGradientModeVertical);
    g.FillRectangle(&bg, (REAL)0, (REAL)0, (REAL)W, (REAL)H);

    float pad = Sc(22);
    float tb = Sc(46);
    DrawAppGlyph(g, pad, (tb - Sc(24)) / 2, Sc(24), g_theme.accent, g_theme.card2);
    DrawStr(g, L"ZoneFull", pad + Sc(34), 0, Sc(120), tb, Sc(14.5), g_theme.text, 0, true);
    DrawStr(g, T(L"分区全屏", L"Zone fullscreen"), pad + Sc(108), 0, Sc(112), tb, Sc(12), g_theme.muted, 0,
            false);

    // canvas
    DrawCanvas(g);

    for (size_t i = 0; i < s_w.size(); i++) {
        const Wdg& w = s_w[i];
        bool hov = (s_hover == w.id) && w.id != 0;

        switch (w.kind) {
            case WK_SEG: {
                if (w.id == ID_SEG_ON) {
                    const Wdg* b = nullptr;
                    for (size_t k = 0; k < s_w.size(); k++)
                        if (s_w[k].id == ID_SEG_OFF) b = &s_w[k];
                    if (b) DrawSeg(g, w, *b);
                }
                break;
            }
            case WK_PILL:
                DrawPill(g, w.r, g_set.enabled && engine::Enabled());
                break;
            case WK_TAB:
                break;  // drawn in DrawTabs
            case WK_BTN: {
                if (w.id == ID_BTN_CLOSE || w.id == ID_BTN_MIN) {
                    if (hov) FillRound(g, w.r, Sc(8), GC(g_theme.text, 20));
                    float cx = w.r.x + w.r.w / 2, cy = w.r.y + w.r.h / 2, d = Sc(4.5);
                    Pen pen(GC(hov ? g_theme.text : g_theme.muted), 1.5f);
                    if (w.id == ID_BTN_CLOSE) {
                        g.DrawLine(&pen, cx - d, cy - d, cx + d, cy + d);
                        g.DrawLine(&pen, cx - d, cy + d, cx + d, cy - d);
                    } else {
                        g.DrawLine(&pen, cx - d, cy + Sc(1), cx + d, cy + Sc(1));
                    }
                } else {
                    DrawButton(g, w.r, w.label, hov, s_press == w.id, false);
                }
                break;
            }
            case WK_TOGGLE:
                DrawToggle(g, w.r, w.label, w.on, hov, true);
                break;
            case WK_DROP:
                DrawDrop(g, w);
                break;
            case WK_SWATCH:
                if (w.value >= 0 && w.value < kThemeCount)
                    DrawSwatch(g, w.r, w.value, g_themeIdx == w.value, hov);
                break;
            case WK_LABEL: {
                if (w.id == 1) {
                    DrawStr(g, engine::Status(), w.r.x, w.r.y, w.r.w, w.r.h, Sc(11.5), g_theme.muted, 0, false);
                } else if (!w.label.empty()) {
                    DrawStr(g, w.label, w.r.x, w.r.y, w.r.w, w.r.h, Sc(12.5),
                            w.on ? g_theme.muted : g_theme.text, 0, w.on ? false : true);
                }
                break;
            }
            default:
                break;
        }
    }

    DrawTabs(g, W, pad);
    if (g_theme.light) StrokeRound(g, R4(0.5f, 0.5f, W - 1, H - 1), Sc(8), g_theme.line, 1.0f);

    // hint under prefs, in the free cell of right column
    R4 hint;
    bool got = false;
    for (size_t i = 0; i < s_w.size(); i++) {
        if (s_w[i].kind == WK_TOGGLE && s_w[i].id == ID_TOG_STARTMIN) {
            hint = R4(s_w[i].r.x, s_w[i].r.y + s_w[i].r.h + Sc(6), s_w[i].r.w, Sc(30));
            got = true;
        }
    }
    if (got)
        DrawStr(g, T(L"以管理员身份运行，可控制管理员权限的程序", L"Run as admin to control elevated apps"),
                hint.x, hint.y, W - Sc(22) - hint.x, hint.h,
                Sc(10), GC(g_theme.muted, 190), 0, false);
}

// ---------------- hit testing ----------------
int HitTest(float x, float y) {
    for (int i = (int)s_w.size() - 1; i >= 0; i--) {
        if (s_w[i].kind == WK_LABEL) continue;
        if (s_w[i].r.Hit(x, y)) return i;
    }
    return -1;
}

int ZoneFromPoint(float x, float y) {
    MonState* ms = CurMon();
    if (!ms) return -1;
    if (!s_fit.Hit(x, y)) return -1;
    float fx = (x - s_fit.x) / s_fit.w;
    float fy = (y - s_fit.y) / s_fit.h;
    if (fx < 0 || fx > 1 || fy < 0 || fy > 1) return -1;
    int px = ms->info.rc.left + (int)(fx * RW(ms->info.rc));
    int py = ms->info.rc.top + (int)(fy * RH(ms->info.rc));
    for (int i = 0; i < (int)ms->zones.size(); i++)
        if (PtInRect(&ms->zones[i], POINT{px, py})) return i;
    return -1;
}

// ---------------- build ----------------
void Build() {
    s_w.clear();
    if (!s_wnd) return;
    RECT cr;
    GetClientRect(s_wnd, &cr);
    float W = (float)cr.right, H = (float)cr.bottom;
    if (W < 10 || H < 10) return;
    s_sc = DpiScale(s_wnd);
    float s = s_sc;
    float pad = Sc(22);

    float tb = Sc(46);
    s_dragArea = R4(0, 0, W - Sc(130), tb);
    float bsz = Sc(26);
    AddW(WK_BTN, ID_BTN_CLOSE, R4(W - pad - bsz + Sc(8), (tb - bsz) / 2, bsz, bsz));
    AddW(WK_BTN, ID_BTN_MIN, R4(W - pad - bsz * 2 + Sc(2), (tb - bsz) / 2, bsz, bsz));

    float y = tb + Sc(8);
    float segW = Sc(190), segH = Sc(34);
    AddW(WK_SEG, ID_SEG_ON, R4(pad, y, segW / 2, segH), T(L"启用", L"Enable"), g_set.enabled);
    AddW(WK_SEG, ID_SEG_OFF, R4(pad + segW / 2, y, segW / 2, segH), T(L"暂停", L"Pause"), !g_set.enabled);
    AddW(WK_PILL, 0, R4(W - pad - Sc(122), y, Sc(122), segH));

    y += segH + Sc(18);

    float tabH = Sc(32);
    float tx = pad;
    for (int i = 0; i < (int)g_mons.size(); i++) {
        float tw = MeasureStr(g_mons[i].info.friendly, Sc(13)) + Sc(30);
        if (tw < Sc(92)) tw = Sc(92);
        if (tx + tw > W - pad) tw = W - pad - tx;
        if (tw < Sc(50)) break;
        AddW(WK_TAB, ID_TAB0 + i, R4(tx, y, tw, tabH), g_mons[i].info.friendly, i == g_curMon, i);
        tx += tw + Sc(4);
    }
    y += tabH + Sc(12);

    float bottom = Sc(20) + Sc(10) + Sc(34) + Sc(16) + Sc(18) + Sc(8) + Sc(5 * 38) + Sc(12) + Sc(20) + Sc(8) +
                   Sc(34) + Sc(18);
    float availH = H - y - bottom;
    if (availH < Sc(150)) availH = Sc(150);

    // make the card hug the monitor's aspect ratio instead of always filling
    float aspect = 1.777f;
    if (!g_mons.empty() && RH(g_mons[g_curMon].info.rc) > 0)
        aspect = (float)RW(g_mons[g_curMon].info.rc) / (float)RH(g_mons[g_curMon].info.rc);
    float idealH = (W - pad * 2 - Sc(36)) / aspect + Sc(36);
    float canvasH = idealH < availH ? idealH : availH;
    if (canvasH < Sc(150)) canvasH = Sc(150);
    if (canvasH > availH) canvasH = availH;

    s_canvasBox = R4(pad, y, W - pad * 2, canvasH);
    AddW(WK_CANVAS, 0, s_canvasBox);

    MonState* ms = CurMon();
    s_fit = R4(0, 0, 0, 0);
    if (ms) s_fit = ComputeFit(Inset(s_canvasBox, Sc(18)), RW(ms->info.rc), RH(ms->info.rc));

    // bottom block is anchored to the window bottom
    y = H - bottom;
    s_resBox = R4(pad, y, W - pad * 2, Sc(20));
    y += Sc(20) + Sc(10);

    float dropW = W - pad * 2 - Sc(72) - Sc(116) - Sc(10);
    AddW(WK_LABEL, 0, R4(pad, y, Sc(70), Sc(34)), T(L"当前布局", L"Layout"));
    {
        MonState* cm = CurMon();
        AddW(WK_DROP, ID_DROP_LAYOUT, R4(pad + Sc(72), y, dropW, Sc(34)), cm ? cm->layout.name : L"");
    }
    AddW(WK_BTN, ID_BTN_EDIT, R4(W - pad - Sc(116), y, Sc(116), Sc(34)), T(L"编辑布局...", L"Edit layout..."));

    y += Sc(34) + Sc(16);
    AddW(WK_LABEL, 0, R4(pad, y, Sc(200), Sc(18)), T(L"首选项", L"Preferences"), true);
    y += Sc(18) + Sc(8);

    float colW = (W - pad * 2 - Sc(36)) / 2;
    float rowH = Sc(38);
    struct Row {
        int id;
        const wchar_t* label;
        bool on;
    };
    Row left[5] = {{ID_TOG_MAXIMIZE, T(L"最大化也约束进区域", L"Confine maximized too"), g_set.confineMaximize},
                   {ID_TOG_SHOWZONE, T(L"拖拽时显示区域", L"Show zones on drag"), g_set.showOverlay},
                   {ID_TOG_COVERTB, T(L"覆盖任务栏", L"Cover taskbar"), g_set.coverTaskbar},
                   {ID_TOG_SNAP, T(L"拖放自动吸附", L"Snap on drop"), g_set.snapOnDrop},
                   {ID_TOG_TRAY, T(L"在托盘中显示", L"Show in tray"), g_set.trayIcon}};
    Row right[3] = {{ID_TOG_AUTOEN, T(L"启动时自动启用", L"Start enabled"), g_set.enabled},
                    {ID_TOG_AUTOSTART, T(L"随 Windows 启动", L"Start with Windows"), g_set.autostart},
                    {ID_TOG_STARTMIN, T(L"启动时最小化", L"Start minimized"), g_set.startMinimized}};
    for (int i = 0; i < 5; i++)
        AddW(WK_TOGGLE, left[i].id, R4(pad, y + i * rowH, colW, Sc(32)), left[i].label, left[i].on);
    for (int i = 0; i < 3; i++)
        AddW(WK_TOGGLE, right[i].id, R4(pad + colW + Sc(36), y + i * rowH, colW, Sc(32)),
             right[i].label, right[i].on);

    y += rowH * 5 + Sc(14);
    s_statusBox = R4(pad, y, W - pad * 2, Sc(20));
    AddW(WK_LABEL, 1, s_statusBox, L"");
    y += Sc(20) + Sc(8);

    AddW(WK_BTN, ID_BTN_KEYS, R4(pad, y, Sc(132), Sc(34)), T(L"键盘快捷键...", L"Shortcuts..."));
    if (!engine::Elevated())
        AddW(WK_BTN, ID_BTN_ELEVATE, R4(pad + Sc(140), y, Sc(148), Sc(34)), T(L"以管理员身份重启", L"Restart as admin"));

    float sws = Sc(26), swgap = Sc(9);
    float totalW = kThemeCount * sws + (kThemeCount - 1) * swgap;
    float sx = W - pad - Sc(54) - totalW;
    AddW(WK_LABEL, 0, R4(sx - Sc(60), y, Sc(58), Sc(34)), T(L"主题", L"Theme"), true);
    for (int i = 0; i < kThemeCount; i++)
        AddW(WK_SWATCH, ID_SW0 + i, R4(sx + i * (sws + swgap), y + (Sc(34) - sws) / 2, sws, sws), L"",
             i == g_themeIdx, i);
    AddW(WK_BTN, ID_BTN_LANG, R4(W - pad - Sc(46), y, Sc(46), Sc(34)), g_lang == 0 ? L"EN" : L"中");
}

// ---------------- actions ----------------
void ApplyEnabled(bool on) {
    engine::SetEnabled(on);
    g_set.enabled = on;
    SaveSettings();
    Build();
    InvalidateRect(s_wnd, nullptr, FALSE);
}

void ToggleSetting(int id) {
    switch (id) {
        case ID_TOG_SHOWZONE:
            g_set.showOverlay = !g_set.showOverlay;
            if (!g_set.showOverlay) overlay::Hide();
            break;
        case ID_TOG_COVERTB:
            g_set.coverTaskbar = !g_set.coverTaskbar;
            break;
        case ID_TOG_SNAP:
            g_set.snapOnDrop = !g_set.snapOnDrop;
            break;
        case ID_TOG_TRAY: {
            g_set.trayIcon = !g_set.trayIcon;
            if (g_set.trayIcon) {
                TrayInit(s_wnd);
            } else {
                TrayDestroy();
            }
            break;
        }
        case ID_TOG_AUTOEN: {
            ApplyEnabled(!engine::Enabled());
            return;
        }
        case ID_TOG_AUTOSTART:
            ApplyAutostart(!g_set.autostart);
            break;
        case ID_TOG_STARTMIN:
            g_set.startMinimized = !g_set.startMinimized;
            break;
        case ID_TOG_MAXIMIZE:
            g_set.confineMaximize = !g_set.confineMaximize;
            break;
        default:
            return;
    }
    SaveSettings();
    Build();
    InvalidateRect(s_wnd, nullptr, FALSE);
}

// ---------------- dropdown ----------------
// every window paints the same way: render into an offscreen bitmap, then blit
void PaintWindow(HWND h, void (*fn)(Graphics&, float, float)) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(h, &ps);
    RECT cr;
    GetClientRect(h, &cr);
    int W = cr.right, H = cr.bottom;
    if (W <= 0 || H <= 0) {
        EndPaint(h, &ps);
        return;
    }
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
    HGDIOBJ old = SelectObject(mem, bmp);
    {
        Graphics g(mem);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        fn(g, (float)W, (float)H);
    }
    BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(h, &ps);
}

void DDPaint(Graphics& g, float W, float H) {
g.Clear(GC(g_theme.card));
    R4 all(0, 0, (float)W, (float)H);
    FillRound(g, all, Sc(12), g_theme.card);
    StrokeRound(g, all, Sc(12), g_theme.line, 1.0f);
    float ih = s_ddItemH;
    for (int i = 0; i < (int)s_ddItems.size(); i++) {
        float iy = Sc(6) + (i - s_ddScroll) * ih;
        if (iy + ih < 0 || iy > H) continue;
        R4 ir(Sc(6), iy, W - Sc(12), ih);
        if (i == s_ddHover) FillRound(g, ir, Sc(8), Hover(g_theme.card2));
        else if (i == s_ddSel) FillRound(g, ir, Sc(8), GC(g_theme.accent, 34));
        DrawStr(g, s_ddItems[i], ir.x + Sc(12), ir.y, ir.w - Sc(40), ir.h, Sc(12.5),
                i == s_ddSel ? g_theme.accent : g_theme.text, 0, i == s_ddSel);
        if (i == s_ddSel) {
            float cx = ir.x + ir.w - Sc(16), cy = ir.y + ir.h / 2;
            Pen pen(GC(g_theme.accent), 1.8f);
            g.DrawLine(&pen, cx - Sc(5), cy, cx - Sc(1), cy + Sc(4));
            g.DrawLine(&pen, cx - Sc(1), cy + Sc(4), cx + Sc(5), cy - Sc(4));
        }
    }
}

LRESULT CALLBACK DDProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_PAINT:
            PaintWindow(h, DDPaint);
            return 0;
        case WM_MOUSEMOVE: {
            float y = (float)GET_Y_LPARAM(lp);
            int idx = (int)((y - Sc(6)) / s_ddItemH) + s_ddScroll;
            if (idx < 0 || idx >= (int)s_ddItems.size()) idx = -1;
            if (idx != s_ddHover) {
                s_ddHover = idx;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (s_ddHover >= 0 && s_ddOwner)
                PostMessage(s_ddOwner, WM_APP_DD_SEL, (WPARAM)s_ddOwnerId, (LPARAM)s_ddHover);
            DestroyWindow(h);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            s_ddScroll -= delta / WHEEL_DELTA;
            int maxs = (int)s_ddItems.size() - s_ddVisible;
            if (maxs < 0) maxs = 0;
            if (s_ddScroll < 0) s_ddScroll = 0;
            if (s_ddScroll > maxs) s_ddScroll = maxs;
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        case WM_KEYDOWN: {
            if (wp == VK_ESCAPE) DestroyWindow(h);
            else if (wp == VK_RETURN) {
                if (s_ddOwner) PostMessage(s_ddOwner, WM_APP_DD_SEL, (WPARAM)s_ddOwnerId, (LPARAM)s_ddSel);
                DestroyWindow(h);
            } else if (wp == VK_DOWN) {
                if (s_ddSel + 1 < (int)s_ddItems.size()) s_ddSel++;
                InvalidateRect(h, nullptr, FALSE);
            } else if (wp == VK_UP) {
                if (s_ddSel > 0) s_ddSel--;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            if (s_ddWnd == h) s_ddWnd = nullptr;
            return 0;
        default:
            return DefWindowProcW(h, m, wp, lp);
    }
}

void ShowDropdown(int ownerId, const R4& anchor, const vector<wstring>& items, int sel) {
    if (s_ddWnd) {
        DestroyWindow(s_ddWnd);
        s_ddWnd = nullptr;
    }
    static bool reg = false;
    if (!reg) {
        reg = true;
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DDProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = L"ZF_Drop";
        RegisterClassExW(&wc);
    }
    s_ddOwner = s_wnd;
    s_ddOwnerId = ownerId;
    s_ddItems = items;
    s_ddSel = sel;
    s_ddHover = -1;
    s_ddScroll = 0;
    s_ddSc = s_sc;
    s_ddItemH = Sc(34);
    s_ddVisible = (int)items.size();
    if (s_ddVisible > 9) s_ddVisible = 9;
    if (s_ddSel >= s_ddVisible) s_ddScroll = s_ddSel - s_ddVisible + 1;

    POINT pt;
    pt.x = (LONG)anchor.x;
    pt.y = (LONG)(anchor.y + anchor.h + Sc(4));
    ClientToScreen(s_wnd, &pt);
    int w = (int)anchor.w;
    int hgt = (int)(s_ddVisible * s_ddItemH + Sc(12));
    HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    if (pt.y + hgt > mi.rcWork.bottom) pt.y = (LONG)(anchor.y) - hgt - (LONG)Sc(4);
    if (pt.y < mi.rcWork.top) pt.y = mi.rcWork.top;

    s_ddRect = R4((float)pt.x, (float)pt.y, (float)w, (float)hgt);
    s_ddWnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"ZF_Drop", L"", WS_POPUP, pt.x, pt.y, w, hgt,
                              s_wnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!s_ddWnd) return;
    RECT wr;
    GetWindowRect(s_ddWnd, &wr);
    int rr = (int)(Sc(12) * 2);
    HRGN rgn = CreateRoundRectRgn(0, 0, wr.right - wr.left + 1, wr.bottom - wr.top + 1, rr, rr);
    if (rgn) SetWindowRgn(s_ddWnd, rgn, TRUE);
    ShowWindow(s_ddWnd, SW_SHOWNA);
    SetForegroundWindow(s_ddWnd);
    SetFocus(s_ddWnd);
    InvalidateRect(s_ddWnd, nullptr, FALSE);
}

// ---------------- layout editor ----------------
float EdSc(float v) { return v * s_edSc; }

void EdBuild() {
    s_ew.clear();
    RECT cr;
    GetClientRect(s_ed, &cr);
    float W = (float)cr.right, H = (float)cr.bottom;
    s_edSc = DpiScale(s_ed);
    float pad = EdSc(20);
    float tb = EdSc(44);

    Wdg close;
    close.kind = WK_BTN;
    close.id = ED_CLOSE;
    close.r = R4(W - pad - EdSc(24), (tb - EdSc(24)) / 2, EdSc(24), EdSc(24));
    s_ew.push_back(close);

    struct Grp {
        const wchar_t* label;
        int minusId;
        int plusId;
        int value;
    };
    float y = tb + EdSc(2);

    Wdg nameLbl;
    nameLbl.kind = WK_LABEL;
    nameLbl.label = T(L"名称", L"Name");
    nameLbl.r = R4(pad, y, EdSc(44), EdSc(30));
    s_ew.push_back(nameLbl);

    s_edNameBox = R4(pad + EdSc(48), y + EdSc(2), EdSc(226), EdSc(26));
    if (!s_edName) {
        LOGFONTW lf;
        ZeroMemory(&lf, sizeof(lf));
        lf.lfHeight = -(int)(13 * s_edSc);
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        wcscpy_s(lf.lfFaceName, L"Microsoft YaHei UI");
        HFONT f = CreateFontIndirectW(&lf);
        s_edName = CreateWindowExW(0, L"EDIT", s_edL.name.c_str(),
                                   WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10, 10, s_ed,
                                   (HMENU)(INT_PTR)ED_NAME, GetModuleHandleW(nullptr), nullptr);
        if (f) SendMessageW(s_edName, WM_SETFONT, (WPARAM)f, TRUE);
    }
    SetWindowPos(s_edName, nullptr, (int)s_edNameBox.x + (int)EdSc(8),
                 (int)(s_edNameBox.y + (s_edNameBox.h - EdSc(18)) / 2), (int)s_edNameBox.w - (int)EdSc(16),
                 (int)EdSc(18), SWP_NOZORDER);

    if (s_edCustomIdx >= 0) {
        Wdg del;
        del.kind = WK_BTN;
        del.id = ED_DELETE;
        del.label = T(L"删除布局", L"Delete");
        del.r = R4(pad + EdSc(286), y, EdSc(92), EdSc(30));
        s_ew.push_back(del);
    }

    Grp gs[2] = {{T(L"列数", L"Columns"), ED_COL_MINUS, ED_COL_PLUS, s_edL.cols},
                 {T(L"行数", L"Rows"), ED_ROW_MINUS, ED_ROW_PLUS, s_edL.rows}};

    y += EdSc(40);
    float x = pad;
    for (int i = 0; i < 2; i++) {
        Wdg lb;
        lb.kind = WK_LABEL;
        lb.label = gs[i].label;
        lb.r = R4(x, y, EdSc(58), EdSc(30));
        s_ew.push_back(lb);
        x += EdSc(62);

        Wdg mn;
        mn.kind = WK_BTN;
        mn.id = gs[i].minusId;
        mn.label = L"−";
        mn.r = R4(x, y, EdSc(28), EdSc(30));
        s_ew.push_back(mn);
        x += EdSc(30);

        wchar_t bn[16];
        wsprintfW(bn, L"%d", gs[i].value);
        Wdg vv;
        vv.kind = WK_LABEL;
        vv.label = bn;
        vv.r = R4(x, y, EdSc(34), EdSc(30));
        s_ew.push_back(vv);
        x += EdSc(36);

        Wdg pl;
        pl.kind = WK_BTN;
        pl.id = gs[i].plusId;
        pl.label = L"+";
        pl.r = R4(x, y, EdSc(28), EdSc(30));
        s_ew.push_back(pl);
        x += EdSc(46);
    }

    Wdg res;
    res.kind = WK_BTN;
    res.id = ED_RESET;
    res.label = T(L"均分", L"Even");
    res.r = R4(W - pad - EdSc(64), y, EdSc(64), EdSc(30));
    s_ew.push_back(res);

    y += EdSc(40);
    s_edCard = R4(pad, y, W - pad * 2, H - y - EdSc(100));
    Wdg cv;
    cv.kind = WK_CANVAS;
    cv.r = s_edCard;
    s_ew.push_back(cv);

    int mw = RW(s_edMon), mh = RH(s_edMon);
    if (mw <= 0 || mh <= 0) {
        mw = 1920;
        mh = 1080;
    }
    s_edFit = ComputeFit(Inset(s_edCard, EdSc(18)), mw, mh);

    float by = H - EdSc(52);
    Wdg hint;
    hint.kind = WK_LABEL;
    hint.label = T(L"拖动分隔线调整 · Shift+单击拆分 · Alt+单击合并",
                   L"Drag a divider · Shift+click to split · Alt+click to merge");
    hint.r = R4(pad, by - EdSc(2), W - pad * 2 - EdSc(210), EdSc(20));
    s_ew.push_back(hint);

    Wdg cancel;
    cancel.kind = WK_BTN;
    cancel.id = ED_CANCEL;
    cancel.label = T(L"取消", L"Cancel");
    cancel.r = R4(W - pad - EdSc(204), by, EdSc(92), EdSc(34));
    s_ew.push_back(cancel);

    Wdg apply;
    apply.kind = WK_BTN;
    apply.id = ED_APPLY;
    apply.label = T(L"应用到该显示器", L"Apply");
    apply.r = R4(W - pad - EdSc(104), by, EdSc(104), EdSc(34));
    s_ew.push_back(apply);
}

void EdPaint(Graphics& g, float W, float H) {
    LinearGradientBrush bg(Rect(0, 0, (int)W, (int)H), GC(g_theme.bg2), GC(g_theme.bg),
                           LinearGradientModeVertical);
    g.FillRectangle(&bg, (REAL)0, (REAL)0, (REAL)W, (REAL)H);
    float pad = EdSc(20);
    DrawAppGlyph(g, pad, EdSc(8), EdSc(20), g_theme.accent, g_theme.card2);
    DrawStr(g, T(L"编辑布局", L"Edit layout"), pad + EdSc(28), 0, EdSc(160), EdSc(44), EdSc(14), g_theme.text, 0,
            true);
    if (s_edNameBox.w > 0) {
        FillRound(g, s_edNameBox, EdSc(8), g_theme.card2);
        StrokeRound(g, s_edNameBox, EdSc(8), g_theme.line, 1.0f);
    }

    // canvas card
    FillRound(g, s_edCard, EdSc(16), g_theme.card);
    FillRound(g, s_edFit, EdSc(8), g_theme.bg2);

    Layout L = s_edL;
    NormalizeLayout(L);
    vector<float> xs, ys;
    xs.push_back(0);
    float acc = 0;
    for (int i = 0; i < L.cols; i++) {
        acc += L.cw[i];
        xs.push_back(acc);
    }
    ys.push_back(0);
    acc = 0;
    for (int i = 0; i < L.rows; i++) {
        acc += L.ch[i];
        ys.push_back(acc);
    }
    int mw = RW(s_edMon), mh = RH(s_edMon);
    if (mw <= 0 || mh <= 0) {
        mw = 1920;
        mh = 1080;
    }
    float sx = s_edFit.w / (float)mw, sy = s_edFit.h / (float)mh;
    float rad = EdSc(8);
    vector<RECT> zs = ZonesOf(L, s_edMon);
    for (int i = 0; i < (int)zs.size(); i++) {
        const RECT& z = zs[i];
        R4 rz(s_edFit.x + (z.left - s_edMon.left) * sx, s_edFit.y + (z.top - s_edMon.top) * sy,
              RW(z) * sx, RH(z) * sy);
        FillRound(g, rz, rad, g_theme.light ? GC(g_theme.accent, 26) : GC(CLR(255, 238, 226, 196), 10));
        StrokeRound(g, rz, rad, GC(g_theme.accent, 130), 1.0f);
        wchar_t num[8];
        wsprintfW(num, L"%d", i + 1);
        bool tiny = rz.w < EdSc(80) || rz.h < EdSc(56);
        if (tiny) {
            DrawStr(g, num, rz.x, rz.y + rz.h / 2 - EdSc(12), rz.w, EdSc(24), EdSc(14),
                    GC(g_theme.accent, 230), 1, true);
        } else {
            float ty = rz.y + rz.h * 0.30f;
            DrawStr(g, num, rz.x, ty - EdSc(12), rz.w, EdSc(24), EdSc(16), GC(g_theme.accent, 230), 1, true);
            DrawStr(g, PxLabel(RW(z), RH(z)), rz.x, ty + EdSc(13), rz.w, EdSc(18), EdSc(11),
                    GC(g_theme.text, 200), 1, false);
        }
    }
    // dividers
    for (int i = 1; i < L.cols; i++) {
        float x = s_edFit.x + xs[i] * s_edFit.w;
        for (int r = 0; r < L.rows; r++) {
            if (L.cell[r * L.cols + i - 1] == L.cell[r * L.cols + i]) continue;
            float y1 = s_edFit.y + ys[r] * s_edFit.h;
            float y2 = s_edFit.y + ys[r + 1] * s_edFit.h;
            DrawLine(g, x, y1, x, y2, g_theme.text, 2.0f);
            float cy = (y1 + y2) / 2;
            FillRound(g, R4(x - EdSc(3), cy - EdSc(13), EdSc(6), EdSc(26)), EdSc(3), GC(g_theme.text, 200));
        }
    }
    for (int i = 1; i < L.rows; i++) {
        float y = s_edFit.y + ys[i] * s_edFit.h;
        for (int c = 0; c < L.cols; c++) {
            if (L.cell[(i - 1) * L.cols + c] == L.cell[i * L.cols + c]) continue;
            float x1 = s_edFit.x + xs[c] * s_edFit.w;
            float x2 = s_edFit.x + xs[c + 1] * s_edFit.w;
            DrawLine(g, x1, y, x2, y, g_theme.text, 2.0f);
            float cx = (x1 + x2) / 2;
            FillRound(g, R4(cx - EdSc(13), y - EdSc(3), EdSc(26), EdSc(6)), EdSc(3), GC(g_theme.text, 200));
        }
    }
    StrokeRound(g, s_edFit, EdSc(8), g_theme.line, 1.0f);

    wchar_t buf[96];
    wsprintfW(buf, T(L"%d 个区域   ·   %s", L"%d zones   ·   %s"), (int)zs.size(),
              g_mons[g_curMon].info.friendly.c_str());
    DrawStr(g, buf, s_edCard.x, s_edCard.y + s_edCard.h + EdSc(4), s_edCard.w, EdSc(20), EdSc(11), g_theme.muted, 1,
            false);

    for (size_t i = 0; i < s_ew.size(); i++) {
        const Wdg& w = s_ew[i];
        bool hov = (s_edHover == (int)i);
        if (w.kind == WK_BTN) {
            if (w.id == ED_CLOSE) {
                if (hov) FillRound(g, w.r, EdSc(8), GC(g_theme.text, 20));
                float cx = w.r.x + w.r.w / 2, cy = w.r.y + w.r.h / 2, d = EdSc(4.5);
                Pen pen(GC(hov ? g_theme.text : g_theme.muted), 1.5f);
                g.DrawLine(&pen, cx - d, cy - d, cx + d, cy + d);
                g.DrawLine(&pen, cx - d, cy + d, cx + d, cy - d);
            } else if (w.id == ED_APPLY) {
                DrawButton(g, w.r, w.label, hov, s_edPress == (int)i, true);
            } else {
                DrawButton(g, w.r, w.label, hov, s_edPress == (int)i, false);
            }
        } else if (w.kind == WK_LABEL) {
            DrawStr(g, w.label, w.r.x, w.r.y, w.r.w, w.r.h, EdSc(12), g_theme.muted, 0, false);
        }
    }
}

void EdApply() {
    if (g_curMon < 0 || g_curMon >= (int)g_mons.size()) return;
    NormalizeLayout(s_edL);
    s_edL.custom = true;
    if (s_edName) {
        wchar_t buf[128];
        GetWindowTextW(s_edName, buf, 128);
        wstring nm = buf;
        while (!nm.empty() && (nm[0] == L' ' || nm[0] == L'\t')) nm.erase(0, 1);
        while (!nm.empty() && (nm.back() == L' ' || nm.back() == L'\t')) nm.pop_back();
        if (!nm.empty()) s_edL.name = nm;
    }
    if (s_edL.name.empty()) s_edL.name = T(L"自定义布局", L"Custom layout");

    MonPref& mp = g_set.mons[g_mons[g_curMon].info.device];
    if (s_edCustomIdx >= 0 && s_edCustomIdx < (int)g_set.customs.size()) {
        g_set.customs[s_edCustomIdx] = s_edL;
    } else {
        g_set.customs.push_back(s_edL);
        s_edCustomIdx = (int)g_set.customs.size() - 1;
    }
    mp.preset = -1;
    mp.customIdx = s_edCustomIdx;
    RebuildMonitorStates();
    SaveSettings();
}

void EdDelete() {
    if (s_edCustomIdx < 0 || s_edCustomIdx >= (int)g_set.customs.size()) return;
    if (MessageBoxW(s_ed, T(L"确定要删除这个布局吗？其他正在使用它的显示器会回到四宫格。",
                            L"Delete this layout? Monitors using it fall back to Grid 2x2."),
                    T(L"删除布局", L"Delete layout"), MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
        return;
    int del = s_edCustomIdx;
    g_set.customs.erase(g_set.customs.begin() + del);
    for (map<wstring, MonPref>::iterator it = g_set.mons.begin(); it != g_set.mons.end(); ++it) {
        if (it->second.preset >= 0) continue;
        if (it->second.customIdx == del) {
            it->second.preset = 3;
            it->second.customIdx = 0;
        } else if (it->second.customIdx > del) {
            it->second.customIdx--;
        }
    }
    SaveSettings();
    RebuildMonitorStates();
    DestroyWindow(s_ed);
}

LRESULT CALLBACK EdProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintWindow(h, EdPaint);
            return 0;
        case WM_MOUSEMOVE: {
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            int hov = -1;
            for (int i = 0; i < (int)s_ew.size(); i++)
                if (s_ew[i].kind == WK_BTN && s_ew[i].r.Hit(x, y)) hov = i;
            if (hov != s_edHover) {
                s_edHover = hov;
                InvalidateRect(h, nullptr, FALSE);
            }
            if (s_edDrag >= 0) {
                Layout& L = s_edL;
                if (s_edDrag < 100) {
                    int i = s_edDrag;  // divider between col i-1 and i
                    float f = (x - s_edFit.x) / s_edFit.w;
                    float left = 0;
                    for (int k = 0; k < i - 1; k++) left += L.cw[k];
                    float right = left + L.cw[i - 1] + L.cw[i];
                    if (f < left + 0.06f) f = left + 0.06f;
                    if (f > right - 0.06f) f = right - 0.06f;
                    L.cw[i - 1] = f - left;
                    L.cw[i] = right - f;
                } else {
                    int i = s_edDrag - 100;
                    float f = (y - s_edFit.y) / s_edFit.h;
                    float top = 0;
                    for (int k = 0; k < i - 1; k++) top += L.ch[k];
                    float bot = top + L.ch[i - 1] + L.ch[i];
                    if (f < top + 0.06f) f = top + 0.06f;
                    if (f > bot - 0.06f) f = bot - 0.06f;
                    L.ch[i - 1] = f - top;
                    L.ch[i] = bot - f;
                }
                s_edPress = -1;
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            // cursor feedback for dividers
            Layout L = s_edL;
            NormalizeLayout(L);
            float acc = 0;
            bool onV = false, onH = false;
            for (int i = 1; i < L.cols; i++) {
                acc += L.cw[i - 1];
                float dx = s_edFit.x + acc * s_edFit.w;
                if (fabs(x - dx) < EdSc(7) && y > s_edFit.y - EdSc(8) && y < s_edFit.y + s_edFit.h + EdSc(8)) onV = true;
            }
            acc = 0;
            for (int i = 1; i < L.rows; i++) {
                acc += L.ch[i - 1];
                float dy = s_edFit.y + acc * s_edFit.h;
                if (fabs(y - dy) < EdSc(7) && x > s_edFit.x - EdSc(8) && x < s_edFit.x + s_edFit.w + EdSc(8)) onH = true;
            }
            SetCursor(LoadCursor(nullptr, onV ? IDC_SIZEWE : (onH ? IDC_SIZENS : IDC_ARROW)));
            return 0;
        }
        case WM_LBUTTONDOWN: {
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            SetCapture(h);
            for (int i = (int)s_ew.size() - 1; i >= 0; i--) {
                if (s_ew[i].kind != WK_BTN || !s_ew[i].r.Hit(x, y)) continue;
                s_edPress = i;
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            // Shift+click splits a zone, Alt+click merges it with its neighbour
            if (s_edFit.Hit(x, y)) {
                bool sh = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                bool al = (GetKeyState(VK_MENU) & 0x8000) != 0;
                if (sh || al) {
                    int mx = s_edMon.left + (int)((x - s_edFit.x) / s_edFit.w * RW(s_edMon));
                    int my = s_edMon.top + (int)((y - s_edFit.y) / s_edFit.h * RH(s_edMon));
                    bool ch = sh ? SplitZoneAt(s_edL, s_edMon, mx, my) : MergeZoneAt(s_edL, s_edMon, mx, my);
                    if (ch) {
                        EdBuild();
                        InvalidateRect(h, nullptr, FALSE);
                    }
                    return 0;
                }
            }

            Layout L = s_edL;
            NormalizeLayout(L);
            float acc = 0;
            for (int i = 1; i < L.cols; i++) {
                acc += L.cw[i - 1];
                float dx = s_edFit.x + acc * s_edFit.w;
                if (fabs(x - dx) < EdSc(8) && y > s_edFit.y - EdSc(10) && y < s_edFit.y + s_edFit.h + EdSc(10)) {
                    s_edDrag = i;
                    return 0;
                }
            }
            acc = 0;
            for (int i = 1; i < L.rows; i++) {
                acc += L.ch[i - 1];
                float dy = s_edFit.y + acc * s_edFit.h;
                if (fabs(y - dy) < EdSc(8) && x > s_edFit.x - EdSc(10) && x < s_edFit.x + s_edFit.w + EdSc(10)) {
                    s_edDrag = 100 + i;
                    return 0;
                }
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            ReleaseCapture();
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            if (s_edDrag >= 0) {
                s_edDrag = -1;
                return 0;
            }
            int pr = s_edPress;
            s_edPress = -1;
            if (pr < 0 || pr >= (int)s_ew.size()) {
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (!s_ew[pr].r.Hit(x, y)) {
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            int id = s_ew[pr].id;
            if (id == ED_CLOSE || id == ED_CANCEL) {
                DestroyWindow(h);
            } else if (id == ED_APPLY) {
                EdApply();
                DestroyWindow(h);
                Build();
                InvalidateRect(s_wnd, nullptr, FALSE);
            } else if (id == ED_DELETE) {
                EdDelete();
                return 0;
            } else if (id == ED_RESET) {
                Layout L = s_edL;
                for (int i = 0; i < L.cols; i++) L.cw[i] = 1.0f / L.cols;
                for (int i = 0; i < L.rows; i++) L.ch[i] = 1.0f / L.rows;
                s_edL = L;
                InvalidateRect(h, nullptr, FALSE);
            } else if (id == ED_COL_PLUS || id == ED_COL_MINUS) {
                int n = s_edL.cols + (id == ED_COL_PLUS ? 1 : -1);
                if (n >= 1 && n <= 6 && n != s_edL.cols) {
                    s_edL.cols = n;
                    s_edL.cw.assign(n, 1.0f / n);
                    EdBuild();
                }
                InvalidateRect(h, nullptr, FALSE);
            } else if (id == ED_ROW_PLUS || id == ED_ROW_MINUS) {
                int n = s_edL.rows + (id == ED_ROW_PLUS ? 1 : -1);
                if (n >= 1 && n <= 6 && n != s_edL.rows) {
                    s_edL.rows = n;
                    s_edL.ch.assign(n, 1.0f / n);
                    EdBuild();
                }
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_NCHITTEST: {
            POINT p;
            p.x = GET_X_LPARAM(lp);
            p.y = GET_Y_LPARAM(lp);
            POINT cp = p;
            ScreenToClient(h, &cp);
            RECT cr;
            GetClientRect(h, &cr);
            if (cp.y < EdSc(42) && cp.x < cr.right - EdSc(90)) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_SETCURSOR:
            return TRUE;
        case WM_CTLCOLOREDIT: {
            SetTextColor((HDC)wp, RGB(CR(g_theme.text), CG(g_theme.text), CB(g_theme.text)));
            SetBkColor((HDC)wp, RGB(CR(g_theme.card2), CG(g_theme.card2), CB(g_theme.card2)));
            if (!s_edBrush || s_edBrushColor != g_theme.card2) {
                if (s_edBrush) DeleteObject(s_edBrush);
                s_edBrush = CreateSolidBrush(RGB(CR(g_theme.card2), CG(g_theme.card2), CB(g_theme.card2)));
                s_edBrushColor = g_theme.card2;
            }
            return (LRESULT)s_edBrush;
        }
        case WM_CLOSE:
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            if (s_edName) {
                DestroyWindow(s_edName);
                s_edName = nullptr;
            }
            if (s_ed == h) s_ed = nullptr;
            return 0;
        default:
            return DefWindowProcW(h, m, wp, lp);
    }
}

// ---------------- hotkeys window ----------------
void HkPaint(Graphics& g, float W, float H) {
    LinearGradientBrush bg(Rect(0, 0, (int)W, (int)H), GC(g_theme.bg2), GC(g_theme.bg),
                           LinearGradientModeVertical);
    g.FillRectangle(&bg, (REAL)0, (REAL)0, (REAL)W, (REAL)H);
    float sc = DpiScale(s_hk);
    float pad = sc * 20;
    DrawAppGlyph(g, pad, sc * 10, sc * 20, g_theme.accent, g_theme.card2);
    DrawStr(g, T(L"键盘快捷键", L"Keyboard shortcuts"), pad + sc * 28, 0, sc * 240, sc * 44, sc * 14,
            g_theme.text, 0, true);
    if (s_hkClose.w > 0) {
        Pen pen(GC(g_theme.muted), 1.5f);
        float cx = s_hkClose.x + s_hkClose.w / 2, cy = s_hkClose.y + s_hkClose.h / 2, d = sc * 4.5f;
        g.DrawLine(&pen, cx - d, cy - d, cx + d, cy + d);
        g.DrawLine(&pen, cx - d, cy + d, cx + d, cy - d);
    }
    wstring keys[4] = {g_hkText.showZones, g_hkText.snap, g_hkText.release, g_hkText.toggle};
    const wchar_t* desc[] = {T(L"显示 / 隐藏区域提示", L"Show / hide the zone overlay"),
                             T(L"把前台窗口吸附到第 N 个区域", L"Snap the active window into zone N"),
                             T(L"解除当前窗口的分区约束", L"Release the active window from its zone"),
                             T(L"启用 / 暂停分区全屏", L"Enable / pause zone fullscreen")};
    float kw = sc * 118;
    for (int i = 0; i < 4; i++) {
        float w2 = MeasureStr(keys[i], sc * 11, true) + sc * 26;
        if (w2 > kw) kw = w2;
    }
    float y = sc * 58;
    for (int i = 0; i < 4; i++) {
        R4 row(pad, y, W - pad * 2, sc * 34);
        FillRound(g, row, sc * 9, g_theme.card2);
        R4 kb(pad + sc * 10, y + sc * 5, kw, sc * 24);
        FillRound(g, kb, sc * 6, g_theme.card2);
        DrawStr(g, keys[i], kb.x, kb.y, kb.w, kb.h, sc * 11, g_theme.accent, 1, true);
        DrawStr(g, desc[i], kb.x + kb.w + sc * 14, y, W - kb.x - kb.w - sc * 100, sc * 34, sc * 12, g_theme.text,
                0, false);
        R4 eb(W - pad - sc * 54, y + sc * 5, sc * 54, sc * 24);
        FillRound(g, eb, sc * 6, g_theme.accent);
        DrawStr(g, T(L"修改", L"Edit"), eb.x, eb.y, eb.w, eb.h, sc * 11, g_theme.onAccent, 1, true);
        y += sc * 40;
    }
    if (g_snapModTaken)
        DrawStr(g,
                T(L"所选组合键已被其他程序占用，当前使用回退组合", L"Chosen prefix is taken - a fallback is in use"),
                pad, H - sc * 84, W - pad * 2 - sc * 96, sc * 20, sc * 10.5f, g_theme.warn, 0, false);

    DrawStr(g,
            T(L"提示：游戏请选择「无边框窗口 / 窗口化全屏」模式。",
              L"Tip: use Borderless / Windowed fullscreen in games."),
            pad, H - sc * 66, W - pad * 2 - sc * 96, sc * 34, sc * 10.5f, g_theme.muted, 0, false);

    s_hkBtn = R4(W - pad - sc * 84, H - sc * 50, sc * 84, sc * 30);
    FillRound(g, s_hkBtn, sc * 9, g_theme.card2);
    DrawStr(g, T(L"关闭", L"Close"), s_hkBtn.x, s_hkBtn.y, s_hkBtn.w, s_hkBtn.h, sc * 12, g_theme.text, 1, false);
}

LRESULT CALLBACK HkProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintWindow(h, HkPaint);
            return 0;
        case WM_LBUTTONUP: {
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            if (s_hkClose.Hit(x, y) || (s_hkBtn.w > 0 && s_hkBtn.Hit(x, y))) {
                DestroyWindow(h);
                return 0;
            }
            RECT cr;
            GetClientRect(h, &cr);
            float sc2 = DpiScale(h);
            float btnX = (float)cr.right - sc2 * 20 - sc2 * 54;
            int row = (int)((y - sc2 * 58) / (sc2 * 40));
            if (x >= btnX && x <= btnX + sc2 * 54 && row >= 0 && row < 4) {
                if (row == 1) {
                    // snap group: only the prefix is chosen
                    POINT p;
                    p.x = (LONG)btnX;
                    p.y = (LONG)(y + sc2 * 24 + Sc(4));
                    ClientToScreen(h, &p);
                    ScreenToClient(s_wnd, &p);
                    vector<wstring> items;
                    int sel = 0;
                    for (int i = 0; i < 6; i++) {
                        items.push_back(ModLabel(kSnapMods[i]));
                        if (kSnapMods[i] == g_set.snapMods) sel = i;
                    }
                    float pw = Sc(238);
                    ShowDropdown(ID_DD_SNAPMOD, R4((float)p.x + sc2 * 54 - pw, (float)p.y - Sc(4), pw, sc2 * 24),
                                 items, sel);
                } else {
                    OpenCapture(row == 0 ? 0 : (row == 2 ? 1 : 2));
                }
                return 0;
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                DestroyWindow(h);
                return 0;
            }
            return 0;
        case WM_NCHITTEST: {
            POINT cp;
            cp.x = GET_X_LPARAM(lp);
            cp.y = GET_Y_LPARAM(lp);
            ScreenToClient(h, &cp);
            float sc = DpiScale(h);
            // the close button must stay clickable, so it can not be part of the drag area
            if (cp.y < (int)(sc * 42) && !s_hkClose.Hit((float)cp.x, (float)cp.y)) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_CLOSE:
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            if (s_hk == h) s_hk = nullptr;
            return 0;
        default:
            return DefWindowProcW(h, m, wp, lp);
    }
}

// ---------------- hotkey capture window ----------------
void CapPaint(Graphics& g, float W, float H) {
    float sc = DpiScale(s_cap);
    LinearGradientBrush bg(Rect(0, 0, (int)W, (int)H), GC(g_theme.bg2), GC(g_theme.bg), LinearGradientModeVertical);
    g.FillRectangle(&bg, (REAL)0, (REAL)0, (REAL)W, (REAL)H);
    DrawAppGlyph(g, sc * 20, sc * 14, sc * 22, g_theme.accent, g_theme.card2);
    DrawStr(g, T(L"设置快捷键", L"Set shortcut"), sc * 20 + sc * 30, 0, W, sc * 50, sc * 14, g_theme.text, 0, true);

    R4 box(sc * 20, sc * 58, W - sc * 40, sc * 48);
    FillRound(g, box, sc * 10, g_theme.card);
    if (g_theme.light) StrokeRound(g, box, sc * 10, g_theme.line, 1.0f);
    DrawStr(g, T(L"按下新的组合键…", L"Press the new shortcut..."), box.x, box.y, box.w, box.h, sc * 13,
            g_theme.muted, 1, false);

    if (!s_capMsg.empty())
        DrawStr(g, s_capMsg, sc * 20, sc * 112, W - sc * 40, sc * 22, sc * 11, g_theme.warn, 0, false);
    else
        DrawStr(g, T(L"需要 Ctrl / Alt / Shift 中至少一个；Esc 取消", L"Needs Ctrl / Alt / Shift; Esc cancels"), sc * 20,
                sc * 112, W - sc * 40, sc * 22, sc * 10.5f, g_theme.muted, 0, false);
}

LRESULT CALLBACK CapProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintWindow(h, CapPaint);
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            UINT vk = (UINT)wp;
            if (vk == VK_ESCAPE) {
                DestroyWindow(h);
                return 0;
            }
            if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN ||
                vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL)
                return 0;
            UINT mods = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
            if (GetKeyState(VK_MENU) & 0x8000) mods |= MOD_ALT;
            if (GetKeyState(VK_SHIFT) & 0x8000) mods |= MOD_SHIFT;
            if (!mods) {
                s_capMsg = T(L"请至少按住 Ctrl / Alt / Shift 中的一个", L"Hold Ctrl, Alt or Shift as well");
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (s_wnd) PostMessage(s_wnd, WM_APP_CAPTURED, (WPARAM)mods, (LPARAM)vk | ((LPARAM)s_capAction << 16));
            DestroyWindow(h);
            return 0;
        }
        case WM_NCHITTEST: {
            POINT cp;
            cp.x = GET_X_LPARAM(lp);
            cp.y = GET_Y_LPARAM(lp);
            ScreenToClient(h, &cp);
            if (cp.y < (int)(DpiScale(h) * 50)) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_CLOSE:
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            if (s_cap == h) s_cap = nullptr;
            return 0;
        default:
            return DefWindowProcW(h, m, wp, lp);
    }
}

void OpenCapture(int action) {
    if (s_cap) {
        SetForegroundWindow(s_cap);
        return;
    }
    static bool reg = false;
    if (!reg) {
        reg = true;
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = CapProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = L"ZF_Cap";
        wc.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
                                 LR_DEFAULTSIZE | LR_SHARED);
    if (!wc.hIcon) wc.hIcon = MakeAppIcon(32);
        RegisterClassExW(&wc);
    }
    s_capAction = action;
    s_capMsg.clear();
    RECT mr;
    GetWindowRect(s_wnd, &mr);
    float s = DpiScale(s_wnd);
    int w = (int)(420 * s), hgt = (int)(196 * s);
    int x = mr.left + ((mr.right - mr.left) - w) / 2;
    int y = mr.top + ((mr.bottom - mr.top) - hgt) / 2;
    s_cap = CreateWindowExW(WS_EX_TOOLWINDOW, L"ZF_Cap", T(L"设置快捷键", L"Set shortcut"), WS_POPUP, x, y, w, hgt,
                            s_wnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!s_cap) return;
    RoundWindowCorners(s_cap);
    ShowWindow(s_cap, SW_SHOW);
    UpdateWindow(s_cap);
    SetForegroundWindow(s_cap);
    SetFocus(s_cap);
}

// ---------------- main wndproc ----------------
LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintWindow(h, PaintMain);
            return 0;
        case WM_SIZE:
            Build();
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_NCHITTEST: {
            POINT cp;
            cp.x = GET_X_LPARAM(lp);
            cp.y = GET_Y_LPARAM(lp);
            ScreenToClient(h, &cp);
            RECT cr;
            GetClientRect(h, &cr);
            if (cp.y < (int)Sc(46) && cp.x < cr.right - (int)Sc(130)) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_MOUSEMOVE: {
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            int idx = HitTest(x, y);
            int id = (idx >= 0) ? s_w[idx].id : 0;
            int z = -1;
            if (idx >= 0 && s_w[idx].kind == WK_CANVAS) z = ZoneFromPoint(x, y);
            bool needRepaint = false;
            if (id != s_hover) {
                s_hover = id;
                needRepaint = true;
            }
            if (z != s_hoverZone) {
                s_hoverZone = z;
                needRepaint = true;
            }
            if (needRepaint) InvalidateRect(h, nullptr, FALSE);
            if (!s_trackingLeave) {
                TRACKMOUSEEVENT tme;
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = h;
                tme.dwHoverTime = 0;
                TrackMouseEvent(&tme);
                s_trackingLeave = true;
            }
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
            return 0;
        }
        case WM_MOUSELEAVE:
            s_trackingLeave = false;
            if (s_hover != -1 || s_hoverZone != -1) {
                s_hover = -1;
                s_hoverZone = -1;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            int idx = HitTest(x, y);
            if (idx >= 0) {
                s_press = s_w[idx].id;
                int z = (s_w[idx].kind == WK_CANVAS) ? ZoneFromPoint(x, y) : -1;
                if (z >= 0) s_selZone = z;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            int idx = HitTest(x, y);
            int pr = s_press;
            s_press = -1;
            if (idx < 0 || pr == 0 || s_w[idx].id != pr) {
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            int id = s_w[idx].id;
            if (id >= ID_TAB0 && id < ID_TAB0 + 100) {
                g_curMon = id - ID_TAB0;
                s_selZone = 0;
                SaveSettings();
                Build();
            } else if (id == ID_SEG_ON) {
                ApplyEnabled(true);
            } else if (id == ID_SEG_OFF) {
                ApplyEnabled(false);
            } else if (id == ID_BTN_CLOSE) {
                if (g_set.trayIcon) {
                    ShowWindow(h, SW_HIDE);
                    TrayUpdateTip();
                } else {
                    PostMessage(h, WM_COMMAND, 9001, 0);
                }
            } else if (id == ID_BTN_MIN) {
                ShowWindow(h, SW_MINIMIZE);
            } else if (id == ID_DROP_LAYOUT) {
                ShowDropdown(ID_DROP_LAYOUT, s_w[idx].r, LayoutItems(), CurLayoutSel(CurMon()));
                return 0;
            } else if (id == ID_BTN_EDIT) {
                OpenEditor();
                return 0;
            } else if (id == ID_BTN_LANG) {
                g_lang = g_lang == 0 ? 1 : 0;
                g_set.lang = g_lang;
                SaveSettings();
                if (s_ed) DestroyWindow(s_ed);
                if (s_hk) DestroyWindow(s_hk);
                RebuildMonitorStates();  // monitor names are localised too
                engine::RefreshIdleStatus();
                Build();
                InvalidateRect(h, nullptr, FALSE);
                TrayUpdateTip();
                return 0;
            } else if (id == ID_BTN_ELEVATE) {
                engine::RestartElevated();
                return 0;
            } else if (id == ID_BTN_KEYS) {
                OpenHotkeys();
                return 0;
            } else if (id >= ID_SW0 && id < ID_SW0 + kThemeCount) {
                ApplyTheme(id - ID_SW0);
                g_set.theme = g_themeIdx;
                SaveSettings();
                Build();
                InvalidateRect(h, nullptr, FALSE);
                overlay::Refresh();
                return 0;
            } else if (id >= ID_TOG_SHOWZONE && id <= ID_TOG_MAXIMIZE) {
                ToggleSetting(id);
                return 0;
            }
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        case WM_APP_DD_SEL: {
            int id = (int)wp, sel = (int)lp;
            if (id == ID_DROP_LAYOUT) {
                SelectLayout(sel, false);
                Build();
                InvalidateRect(h, nullptr, FALSE);
            } else if (id == ID_DD_SNAPMOD) {
                if (sel >= 0 && sel < 6) {
                    g_set.snapMods = kSnapMods[sel];
                    SaveSettings();
                    HotkeysUnregister(g_mainWnd);
                    HotkeysRegister(g_mainWnd);
                    NotifyHotkeys();
                }
            }
            return 0;
        }
        case WM_APP_CAPTURED: {
            UINT mods = (UINT)wp;
            UINT vk = (UINT)(lp & 0xFFFF);
            int act = (int)(lp >> 16);
            if (act == 0) {
                g_set.hkShowMods = mods;
                g_set.hkShowVk = vk;
            } else if (act == 1) {
                g_set.hkRelMods = mods;
                g_set.hkRelVk = vk;
            } else {
                g_set.hkTogMods = mods;
                g_set.hkTogVk = vk;
            }
            SaveSettings();
            HotkeysUnregister(g_mainWnd);
            HotkeysRegister(g_mainWnd);
            NotifyHotkeys();
            return 0;
        }
        case WM_APP_STATUS:
            if (s_statusBox.w > 0) {
                RECT r;
                r.left = (LONG)s_statusBox.x;
                r.top = (LONG)s_statusBox.y;
                r.right = (LONG)(s_statusBox.x + s_statusBox.w);
                r.bottom = (LONG)(s_statusBox.y + s_statusBox.h);
                InvalidateRect(h, &r, FALSE);
            }
            return 0;
        case WM_APP_WAKE:
            engine::HookMsg(m, wp, lp);
            return 0;
        case WM_APP_TRAY:
            TrayUpdateTip();
            if (LOWORD(lp) == WM_LBUTTONUP) {
                Show(!IsWindowVisible(h));
            } else if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) {
                ShowTrayMenu();
            }
            return 0;
        case WM_APP_HOTKEY + 100:
            Show(true);
            return 0;
        case WM_HOTKEY: {
            int id = (int)wp;
            if (id == 1) {
                if (overlay::Visible())
                    overlay::Hide();
                else
                    overlay::Show(5000);
            } else if (id >= 2 && id <= 10) {
                engine::SnapForegroundToZone(id - 2);
            } else if (id == 11) {
                engine::ReleaseForeground();
            } else if (id == 12) {
                ApplyEnabled(!engine::Enabled());
                TrayUpdateTip();
            }
            return 0;
        }
        case WM_COMMAND:
            if (wp == 9001) {
                g_exiting = true;
                DestroyWindow(h);
            }
            return 0;
        case WM_TIMER:
            if (wp == 1) {
                engine::Poll();
                overlay::Tick();
            }
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
            RebuildMonitorStates();
            Build();
            EnsureOnScreen();
            overlay::OnMonitorChange();
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_CLOSE:
            if (g_set.trayIcon && !g_exiting) {
                if (!IsIconic(h)) {
                    RECT wr;
                    GetWindowRect(h, &wr);
                    g_set.winRect = wr;
                }
                ShowWindow(h, SW_HIDE);
                TrayUpdateTip();
                return 0;
            }
            g_exiting = true;
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            if (s_wnd && !IsIconic(s_wnd)) {
                RECT wr;
                GetWindowRect(s_wnd, &wr);
                if (wr.right - wr.left > 100) g_set.winRect = wr;
            }
            SaveSettings();
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(h, m, wp, lp);
    }
}

}  // namespace

// ---------------- public API ----------------
void Create() {
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"ZF_Main";
    wc.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
                                 LR_DEFAULTSIZE | LR_SHARED);
    if (!wc.hIcon) wc.hIcon = MakeAppIcon(32);
    wc.hIconSm = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_SHARED);
    if (!wc.hIconSm) wc.hIconSm = MakeAppIcon(16);
    RegisterClassExW(&wc);

    HMONITOR hm = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    UINT dpi = 96;
    HDC dc = GetDC(nullptr);
    if (dc) {
        dpi = GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(nullptr, dc);
    }
    float s = (float)dpi / 96.0f;
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int w = (int)(640 * s);
    int hgt = (int)(850 * s);
    int maxH = mi.rcWork.bottom - mi.rcWork.top - (int)(50 * s);
    if (hgt > maxH) hgt = maxH;
    int x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2;
    int y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - hgt) / 2;
    if (g_set.winRect.right - g_set.winRect.left > 100) {
        POINT pt;
        pt.x = g_set.winRect.left + 30;
        pt.y = g_set.winRect.top + 20;
        if (MonitorFromPoint(pt, MONITOR_DEFAULTTONULL) != nullptr) {
            x = g_set.winRect.left;
            y = g_set.winRect.top;
        }
    }

    s_wnd = CreateWindowExW(WS_EX_APPWINDOW, L"ZF_Main", L"ZoneFull", WS_POPUP, x, y, w, hgt, nullptr,
                            nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!s_wnd) return;
    RoundWindowCorners(s_wnd);
    s_sc = s;
    Build();
    EnsureOnScreen();
    SetTimer(s_wnd, 1, 90, nullptr);
    ShowWindow(s_wnd, SW_SHOW);
    UpdateWindow(s_wnd);
}

HWND Wnd() { return s_wnd; }

void Repaint() {
    if (s_wnd) InvalidateRect(s_wnd, nullptr, FALSE);
}

void InvalidateLayout() {
    Build();
    Repaint();
}

void Show(bool show) {
    if (!s_wnd) return;
    ShowWindow(s_wnd, show ? SW_SHOW : SW_HIDE);
    if (show) {
        SetForegroundWindow(s_wnd);
        InvalidateLayout();
    }
}

void ToggleVisible() {
    if (!s_wnd) return;
    Show(!IsWindowVisible(s_wnd));
}

void OnMonitorsChanged() {
    RebuildMonitorStates();
    Build();
    Repaint();
}

void SyncEnabledUi() {
    Build();
    Repaint();
}

void NotifyHotkeys() {
    if (s_hk) InvalidateRect(s_hk, nullptr, FALSE);
}

void OpenEditor() {
    if (s_ed) {
        SetForegroundWindow(s_ed);
        return;
    }
    MonState* ms = CurMon();
    if (!ms) return;
    s_edMon = ms->info.rc;
    MonPref& mp = g_set.mons[ms->info.device];
    if (mp.preset < 0 && mp.customIdx >= 0 && mp.customIdx < (int)g_set.customs.size()) {
        s_edCustomIdx = mp.customIdx;
        s_edL = g_set.customs[mp.customIdx];
    } else {
        s_edCustomIdx = -1;  // a preset: applying saves it as a new layout
        s_edL = ms->layout;
        s_edL.name = UniqueLayoutName();
    }
    s_edL.custom = true;
    if (s_edL.cols < 1) s_edL = GridLayout(T(L"自定义布局", L"Custom layout"), 2, 2);
    NormalizeLayout(s_edL);
    s_edDrag = -1;

    static bool reg = false;
    if (!reg) {
        reg = true;
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = EdProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = L"ZF_Editor";
        wc.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
                                 LR_DEFAULTSIZE | LR_SHARED);
    if (!wc.hIcon) wc.hIcon = MakeAppIcon(32);
        RegisterClassExW(&wc);
    }

    RECT mr;
    GetWindowRect(s_wnd, &mr);
    float s = DpiScale(s_wnd);
    int w = (int)(680 * s), hgt = (int)(566 * s);
    int x = mr.left + ((mr.right - mr.left) - w) / 2;
    int y = mr.top + ((mr.bottom - mr.top) - hgt) / 2;
    s_ed = CreateWindowExW(WS_EX_TOOLWINDOW, L"ZF_Editor", T(L"编辑布局", L"Edit layout"), WS_POPUP, x, y, w, hgt, s_wnd, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
    if (!s_ed) return;
    RoundWindowCorners(s_ed);
    EdBuild();
    ShowWindow(s_ed, SW_SHOW);
    UpdateWindow(s_ed);
    SetForegroundWindow(s_ed);
}

void OpenHotkeys() {
    if (s_hk) {
        SetForegroundWindow(s_hk);
        return;
    }
    static bool reg = false;
    if (!reg) {
        reg = true;
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = HkProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = L"ZF_Keys";
        wc.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
                                 LR_DEFAULTSIZE | LR_SHARED);
    if (!wc.hIcon) wc.hIcon = MakeAppIcon(32);
        RegisterClassExW(&wc);
    }
    RECT mr;
    GetWindowRect(s_wnd, &mr);
    float s = DpiScale(s_wnd);
    int w = (int)(520 * s), hgt = (int)(368 * s);
    int x = mr.left + ((mr.right - mr.left) - w) / 2;
    int y = mr.top + ((mr.bottom - mr.top) - hgt) / 2;
    s_hk = CreateWindowExW(WS_EX_TOOLWINDOW, L"ZF_Keys", T(L"键盘快捷键", L"Shortcuts"), WS_POPUP, x, y, w, hgt, s_wnd, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
    if (!s_hk) return;
    RoundWindowCorners(s_hk);
    s_hkClose = R4(w - 44 * s, 10 * s, 24 * s, 24 * s);
    s_hkBtn = R4(0, 0, 0, 0);
    ShowWindow(s_hk, SW_SHOW);
    UpdateWindow(s_hk);
    SetForegroundWindow(s_hk);
}

}  // namespace ui
