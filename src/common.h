// common.h - shared includes and small helpers for ZoneFull
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <commdlg.h>
#include <algorithm>
#include <string>
#include <vector>
#include <map>
#include <cmath>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <objidl.h>
#include <gdiplus.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")

using std::wstring;
using std::vector;
using std::map;

typedef unsigned long long u64;

// ---- colors (0xAARRGGBB) ----
#define CLR(a, r, g, b) \
    ((DWORD)(((DWORD)(BYTE)(a) << 24) | ((DWORD)(BYTE)(r) << 16) | ((DWORD)(BYTE)(g) << 8) | (DWORD)(BYTE)(b)))
#define CA(c) ((BYTE)(((c) >> 24) & 0xFF))
#define CR(c) ((BYTE)(((c) >> 16) & 0xFF))
#define CG(c) ((BYTE)(((c) >> 8) & 0xFF))
#define CB(c) ((BYTE)((c) & 0xFF))

inline Gdiplus::Color GC(DWORD c) { return Gdiplus::Color(CA(c), CR(c), CG(c), CB(c)); }
inline Gdiplus::Color GC(DWORD c, BYTE a) { return Gdiplus::Color(a, CR(c), CG(c), CB(c)); }

// ---- rect helpers ----
inline RECT MK(int l, int t, int r, int b) { RECT x; x.left = l; x.top = t; x.right = r; x.bottom = b; return x; }
inline int RW(const RECT& r) { return r.right - r.left; }
inline int RH(const RECT& r) { return r.bottom - r.top; }
inline RECT ROff(const RECT& r, int dx, int dy) { return MK(r.left + dx, r.top + dy, r.right + dx, r.bottom + dy); }
inline POINT RCen(const RECT& r) { POINT p; p.x = (r.left + r.right) / 2; p.y = (r.top + r.bottom) / 2; return p; }
inline bool RNear(const RECT& a, const RECT& b, int tol) {
    return abs(a.left - b.left) <= tol && abs(a.top - b.top) <= tol &&
           abs(a.right - b.right) <= tol && abs(a.bottom - b.bottom) <= tol;
}
inline bool REmpty(const RECT& r) { return r.right <= r.left || r.bottom <= r.top; }

// float rect for GDI+ layout math
struct R4 {
    float x, y, w, h;
    R4() : x(0), y(0), w(0), h(0) {}
    R4(float _x, float _y, float _w, float _h) : x(_x), y(_y), w(_w), h(_h) {}
    Gdiplus::RectF F() const { return Gdiplus::RectF(x, y, w, h); }
    bool Hit(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

// ---- drawing helpers (common.cpp) ----
void DrawStr(Gdiplus::Graphics& g, const wstring& s, float x, float y, float w, float h,
             float px, Gdiplus::Color color, int align, bool bold = false);
float MeasureStr(const wstring& s, float px, bool bold = false);
void FillRound(Gdiplus::Graphics& g, R4 r, float rad, Gdiplus::Color color);
void StrokeRound(Gdiplus::Graphics& g, R4 r, float rad, Gdiplus::Color color, float width);
void DrawLine(Gdiplus::Graphics& g, float x1, float y1, float x2, float y2, Gdiplus::Color color, float w);
void DrawAppGlyph(Gdiplus::Graphics& g, float x, float y, float size, DWORD accent, DWORD tile);
wstring ExecNameOf(DWORD pid);
wstring ExePathOf(DWORD pid);
void RoundWindowCorners(HWND h);

inline float DpiScale(HWND h) {
    UINT d = 96;
    if (h) d = GetDpiForWindow(h);
    if (!d) d = 96;
    return (float)d / 96.0f;
}
