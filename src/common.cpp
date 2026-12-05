// common.cpp - drawing + process helpers
#include "common.h"

using namespace Gdiplus;

static void RoundPath(GraphicsPath& p, const RectF& r, float rad) {
    float d = rad * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    p.Reset();
    p.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    p.CloseFigure();
}

void FillRound(Graphics& g, R4 r, float rad, Color color) {
    if (r.w <= 0 || r.h <= 0) return;
    GraphicsPath p;
    RoundPath(p, r.F(), rad);
    SolidBrush br(color);
    g.FillPath(&br, &p);
}

void StrokeRound(Graphics& g, R4 r, float rad, Color color, float width) {
    if (r.w <= 0 || r.h <= 0) return;
    GraphicsPath p;
    RoundPath(p, r.F(), rad);
    Pen pen(color, width);
    g.DrawPath(&pen, &p);
}

void FillRectS(Graphics& g, R4 r, Color color) {
    SolidBrush br(color);
    g.FillRectangle(&br, r.F());
}

void DrawLine(Graphics& g, float x1, float y1, float x2, float y2, Color color, float w) {
    Pen pen(color, w);
    g.DrawLine(&pen, x1, y1, x2, y2);
}

void DrawStr(Graphics& g, const wstring& s, float x, float y, float w, float h,
             float px, Color color, int align, bool bold) {
    if (s.empty() || w <= 0) return;
    Font f(L"Microsoft YaHei UI", px, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    StringFormat sf;
    sf.SetAlignment(align == 0 ? StringAlignmentNear : (align == 1 ? StringAlignmentCenter : StringAlignmentFar));
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    SolidBrush br(color);
    g.DrawString(s.c_str(), (INT)s.size(), &f, RectF(x, y, w, h), &sf, &br);
}

float MeasureStr(const wstring& s, float px, bool bold) {
    if (s.empty()) return 0;
    Bitmap tmp(1, 1, PixelFormat32bppARGB);
    Graphics g(&tmp);
    Font f(L"Microsoft YaHei UI", px, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    StringFormat sf;
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    RectF box;
    g.MeasureString(s.c_str(), (INT)s.size(), &f, PointF(0, 0), &sf, &box);
    return box.Width;
}

static BYTE AddC8(BYTE c, int d) {
    int v = (int)c + d;
    return (BYTE)(v > 255 ? 255 : v);
}

// App mark: an accent tile holding a screen split 2:1 — the wide left pane is the
// zone that took over the screen, the narrow right pane is what is left over.
void DrawAppGlyph(Graphics& g, float x, float y, float size, DWORD accent, DWORD tile) {
    (void)tile;

    // snap everything to whole pixels at small sizes, otherwise it looks muddy
    float q = (size <= 64.0f) ? 1.0f : 0.5f;
    x = floorf(x / q + 0.5f) * q;
    y = floorf(y / q + 0.5f) * q;
    size = floorf(size / q + 0.5f) * q;

    float rad = floorf(size * 0.26f / q + 0.5f) * q;
    R4 bg(x, y, size, size);

    GraphicsPath path;
    {
        float d = rad * 2.0f;
        RectF r(x, y, size, size);
        path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
        path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
        path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
        path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
        path.CloseFigure();
    }

    if (size <= 32.0f) {
        SolidBrush flat(GC(accent));
        g.FillPath(&flat, &path);
    } else {
        DWORD top = CLR(255, AddC8(CR(accent), 28), AddC8(CG(accent), 28), AddC8(CB(accent), 28));
        LinearGradientBrush grad(RectF(x, y, size, size), GC(top), GC(accent), LinearGradientModeVertical);
        g.FillPath(&grad, &path);
    }

    float pad = floorf(size * 0.195f / q + 0.5f) * q;
    float sw = size - pad * 2;
    float gap = floorf(size * 0.075f / q + 0.5f) * q;
    if (gap < q) gap = q;

    float avail = sw - gap;
    float leftW = floorf(avail * 2.0f / 3.0f / q + 0.5f) * q;
    float rightW = avail - leftW;
    float pr = floorf(size * 0.055f / q + 0.5f) * q;
    if (pr < q) pr = q;

    R4 left(x + pad, y + pad, leftW, sw);
    FillRound(g, left, pr, CLR(255, 255, 255, 255));
    R4 right(x + pad + leftW + gap, y + pad, rightW, sw);
    FillRound(g, right, pr, CLR(190, 255, 255, 255));
}

void RoundWindowCorners(HWND h) {
    DWORD pref = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(h, (DWMWINDOWATTRIBUTE)33, &pref, sizeof(pref));
}

wstring ExePathOf(DWORD pid) {
    wstring out;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return out;
    wchar_t buf[MAX_PATH * 2];
    DWORD n = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    if (QueryFullProcessImageNameW(h, 0, buf, &n)) out.assign(buf, n);
    CloseHandle(h);
    return out;
}

wstring ExecNameOf(DWORD pid) {
    wstring p = ExePathOf(pid);
    size_t pos = p.find_last_of(L"\\/");
    if (pos != wstring::npos) p = p.substr(pos + 1);
    return p;
}
