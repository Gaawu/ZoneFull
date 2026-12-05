// overlay.cpp - click-through zone HUD drawn above every monitor
#include "app.h"

using namespace Gdiplus;

namespace overlay {
namespace {

vector<HWND> s_wins;
bool s_visible = false;
u64 s_hideAt = 0;
int s_hoverMon = -1;
int s_hoverZone = -1;

inline BYTE Cl(BYTE c, int d) {
    int v = (int)c + d;
    if (v < 0) v = 0;
    return (BYTE)(v > 255 ? 255 : v);
}

// the overlay always sits on a dark scrim, so a dark theme accent has to be lifted
DWORD HudAccent() {
    DWORD a = g_theme.accent;
    int lum = (CR(a) * 3 + CG(a) * 6 + CB(a)) / 10;
    if (lum >= 130) return a;
    int d = 130 - lum;
    if (d > 110) d = 110;
    return CLR(255, Cl(CR(a), d), Cl(CG(a), d), Cl(CB(a), d));
}

int MonIndexOfWin(HWND h) { return (int)(INT_PTR)GetWindowLongPtrW(h, GWLP_USERDATA); }

void BlitLayered(HWND h, Bitmap& bmp, int w, int hgt) {
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -hgt;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib) {
        DeleteDC(mem);
        ReleaseDC(nullptr, screen);
        return;
    }
    HGDIOBJ old = SelectObject(mem, dib);

    {
        Bitmap surface(w, hgt, w * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics sg(&surface);
        sg.SetSmoothingMode(SmoothingModeAntiAlias);
        sg.SetTextRenderingHint(TextRenderingHintAntiAlias);
        sg.SetCompositingMode(CompositingModeSourceOver);
        sg.SetCompositingQuality(CompositingQualityHighQuality);
        sg.DrawImage(&bmp, Rect(0, 0, w, hgt), 0, 0, w, hgt, UnitPixel);
    }

    POINT dst;
    dst.x = 0;
    dst.y = 0;
    RECT wr;
    GetWindowRect(h, &wr);
    dst.x = wr.left;
    dst.y = wr.top;
    SIZE sz;
    sz.cx = w;
    sz.cy = hgt;
    POINT src;
    src.x = 0;
    src.y = 0;
    BLENDFUNCTION bf;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(h, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);

    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

void Paint(HWND h) {
    int idx = MonIndexOfWin(h);
    if (idx < 0 || idx >= (int)g_mons.size()) return;
    MonState& ms = g_mons[idx];
    int w = RW(ms.info.rc), hgt = RH(ms.info.rc);
    if (w <= 0 || hgt <= 0) return;

    Bitmap bmp(w, hgt, PixelFormat32bppPARGB);
    {
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);

        SolidBrush bg(GC(g_theme.scrim, 125));
        g.FillRectangle(&bg, 0, 0, w, hgt);

        float base = (float)hgt / 1080.0f;
        if (base < 0.65f) base = 0.65f;

        for (int i = 0; i < (int)ms.zones.size(); i++) {
            RECT zr = ROff(ms.zones[i], -ms.info.rc.left, -ms.info.rc.top);
            R4 rr((float)zr.left + 5, (float)zr.top + 5, (float)RW(zr) - 10, (float)RH(zr) - 10);
            bool hover = (s_hoverMon == idx && s_hoverZone == i);
            FillRound(g, rr, 10 * base, GC(HudAccent(), hover ? 62 : 26));
            StrokeRound(g, rr, 10 * base, GC(HudAccent(), hover ? 255 : 175), hover ? 3.0f : 2.0f);

            wchar_t num[8];
            wsprintfW(num, L"%d", i + 1);
            float big = 34 * base;
            DrawStr(g, num, rr.x + 18 * base, rr.y + 14 * base, rr.w - 36 * base, big + 8,
                    big, GC(CLR(240, 255, 255, 255)), 0, true);
            wstring pc = ZoneLabel(ms.layout, i);
            DrawStr(g, pc, rr.x + 18 * base, rr.y + 14 * base + big + 6 * base, rr.w - 36 * base, 24 * base,
                    14 * base, GC(CLR(190, 235, 230, 255)), 0, false);
        }

        // hint bar
        wstring hint = T(L"把窗口拖进区域 · 之后按 F11 / 全屏，只会铺满该区域        ",
                         L"Drop a window in a zone, then go fullscreen - it fills that zone        ") +
                       g_hkText.showZones + T(L" 隐藏    ", L" hide    ") + g_hkText.snap +
                       T(L" 吸附", L" snap");
        float hp = 14 * base;
        while (hp > 10 * base && MeasureStr(hint, hp) > w * 0.72f) hp -= 0.5f;
        float tw = MeasureStr(hint, hp);
        float bw = tw + 44 * base;
        float bh = hp + 22 * base;
        R4 bar((w - bw) / 2, 16 * base, bw, bh);
        FillRound(g, bar, bh / 2, GC(g_theme.scrim, 238));
        StrokeRound(g, bar, bh / 2, GC(HudAccent(), 150), 1.0f);
        DrawStr(g, hint, bar.x + 22 * base, bar.y, bw - 44 * base, bh, hp, GC(CLR(245, 240, 236, 250)), 1, false);

        // monitor name
        wstring nm = ms.info.friendly;
        DrawStr(g, nm, 18 * base, (float)hgt - 34 * base, 300 * base, 24 * base, 13 * base,
                GC(CLR(170, 230, 225, 245)), 0, false);
    }
    BlitLayered(h, bmp, w, hgt);
}

void UpdateHover() {
    POINT p;
    GetCursorPos(&p);
    int hm = -1, hz = -1;
    for (int i = 0; i < (int)g_mons.size(); i++) {
        if (!PtInRect(&g_mons[i].info.rc, p)) continue;
        hm = i;
        for (int k = 0; k < (int)g_mons[i].zones.size(); k++)
            if (PtInRect(&g_mons[i].zones[k], p)) {
                hz = k;
                break;
            }
        break;
    }
    if (hm == s_hoverMon && hz == s_hoverZone) return;
    int old = s_hoverMon;
    s_hoverMon = hm;
    s_hoverZone = hz;
    if (old >= 0 && old < (int)s_wins.size()) {
        HWND w = s_wins[old];
        if (w) Paint(w);
    }
    if (hm >= 0 && hm < (int)s_wins.size()) {
        HWND w = s_wins[hm];
        if (w) Paint(w);
    }
}

LRESULT CALLBACK OverlayProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(h, &ps);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wp == 1) {
                if (s_hideAt && GetTickCount64() > s_hideAt) {
                    Hide();
                    return 0;
                }
                UpdateHover();
            }
            return 0;
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        default:
            return DefWindowProcW(h, m, wp, lp);
    }
}

void RegisterClassOnce() {
    static bool done = false;
    if (done) return;
    done = true;
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OverlayProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"ZF_Overlay";
    RegisterClassExW(&wc);
}

}  // namespace

bool Visible() { return s_visible; }

void Hide() {
    if (!s_visible) return;
    for (size_t i = 0; i < s_wins.size(); i++)
        if (s_wins[i]) DestroyWindow(s_wins[i]);
    s_wins.clear();
    s_visible = false;
    s_hideAt = 0;
    s_hoverMon = -1;
    s_hoverZone = -1;
}

void Show(int autoHideMs) {
    RegisterClassOnce();
    s_hideAt = autoHideMs > 0 ? GetTickCount64() + (u64)autoHideMs : 0;
    if (s_visible) {
        for (size_t i = 0; i < s_wins.size(); i++)
            if (s_wins[i]) Paint(s_wins[i]);
        UpdateHover();
        return;
    }
    s_wins.clear();
    for (int i = 0; i < (int)g_mons.size(); i++) {
        const RECT& r = g_mons[i].info.rc;
        HWND h = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                 L"ZF_Overlay", L"ZoneFull 区域提示", WS_POPUP, r.left, r.top, RW(r), RH(r),
                                 nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!h) continue;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)i);
        s_wins.push_back(h);
        Paint(h);
        SetTimer(h, 1, 60, nullptr);
        ShowWindow(h, SW_SHOWNOACTIVATE);
    }
    s_visible = true;
    UpdateHover();
}

void Refresh() {
    if (!s_visible) return;
    for (size_t i = 0; i < s_wins.size(); i++)
        if (s_wins[i]) Paint(s_wins[i]);
}

void Tick() {
    if (s_visible) {
        if (s_hideAt && GetTickCount64() > s_hideAt) Hide();
    }
}

void OnMonitorChange() {
    if (!s_visible) return;
    Hide();
    Show(0);
}

}  // namespace overlay
