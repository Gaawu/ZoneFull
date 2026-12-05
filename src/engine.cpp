// engine.cpp - fullscreen interception & zone enforcement
#include "app.h"

namespace engine {
namespace {

HWND s_notify = nullptr;
HWINEVENTHOOK s_hook = nullptr;
bool s_enabled = false;
wstring s_status = L"已就绪";
u64 s_tick = 0;

struct Rec {
    RECT normal;
    bool haveNormal = false;
    RECT zone;
    bool applied = false;
    bool topmost = false;
    int retries = 0;
};
map<HWND, Rec> s_rec;
map<HWND, u64> s_ignore;
map<wstring, int> s_procZone;  // exe -> last zone, so born-fullscreen windows (OBS projector) land right

bool IsOwnProc(HWND h) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    return pid == GetCurrentProcessId();
}

bool IsShellClass(HWND h) {
    wchar_t cls[128];
    cls[0] = 0;
    GetClassNameW(h, cls, 128);
    static const wchar_t* bad[] = {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd",
                                   L"NotifyIconOverflowWindow", L"Windows.UI.Core.CoreWindow",
                                   L"MultitaskingViewFrame", L"ForegroundStaging", L"XamlExplorerHostIslandWindow"};
    for (int i = 0; i < (int)(sizeof(bad) / sizeof(bad[0])); i++)
        if (wcscmp(cls, bad[i]) == 0) return true;
    return false;
}

bool IsCloaked(HWND h) {
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) return cloaked != 0;
    return false;
}

RECT VisibleBounds(HWND h) {
    RECT r;
    ZeroMemory(&r, sizeof(r));
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) && !IsRectEmpty(&r)) return r;
    GetWindowRect(h, &r);
    return r;
}

bool Eligible(HWND h) {
    if (!h || !IsWindow(h)) return false;
    if (IsHungAppWindow(h)) return false;  // SetWindowPos on a hung app would block our message loop
    if (IsOwnProc(h) || IsShellClass(h)) return false;
    if (!IsWindowVisible(h) || IsIconic(h)) return false;
    if (IsCloaked(h)) return false;
    return true;
}

bool CoversMonitor(const RECT& vb, const RECT& m) {
    int mw = RW(m), mh = RH(m);
    if (mw <= 0 || mh <= 0) return false;
    return RW(vb) >= (int)(mw * 0.94) && RH(vb) >= (int)(mh * 0.94);
}

// "takeover" = the window has taken the screen: either real fullscreen, or a
// maximized window when the user enabled maximize confinement (OBS / 直播伴侣 style apps)
bool IsTakeover(HWND h, const RECT& vb, MonState* ms) {
    if (IsZoomed(h)) {
        if (!g_set.confineMaximize) return false;
        const RECT& w = ms->info.work;
        return RW(vb) >= (int)(RW(w) * 0.96) && RH(vb) >= (int)(RH(w) * 0.96);
    }
    return CoversMonitor(vb, ms->info.rc);
}

bool SelfElevated() {
    HANDLE tok = nullptr;
    BOOL el = FALSE;
    DWORD n = 0;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        TOKEN_ELEVATION te;
        if (GetTokenInformation(tok, TokenElevation, &te, sizeof(te), &n)) el = te.TokenIsElevated;
        CloseHandle(tok);
    }
    return el != FALSE;
}

bool ProcElevated(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    HANDLE tok = nullptr;
    BOOL el = FALSE;
    DWORD n = 0;
    if (OpenProcessToken(h, TOKEN_QUERY, &tok)) {
        TOKEN_ELEVATION te;
        if (GetTokenInformation(tok, TokenElevation, &te, sizeof(te), &n)) el = te.TokenIsElevated;
        CloseHandle(tok);
    }
    CloseHandle(h);
    return el != FALSE;
}

void SetStatus2(const wstring& s) {
    if (s_status == s) return;
    s_status = s;
    if (s_notify) PostMessage(s_notify, WM_APP_STATUS, 0, 0);
}

void IgnoreFor(HWND h, u64 ms) { s_ignore[h] = GetTickCount64() + ms; }

bool ApplyRect(HWND h, const RECT& zone, Rec& r) {
    if (!IsWindow(h) || IsIconic(h)) return false;
    if (IsHungAppWindow(h)) return false;
    if (IsZoomed(h)) {
        BOOL dis = TRUE;  // DWMWA_TRANSITIONS_FORCEDISABLED: no zoom animation while we re-place it
        DwmSetWindowAttribute(h, (DWMWINDOWATTRIBUTE)3, &dis, sizeof(dis));
        ShowWindow(h, SW_RESTORE);
    }

    RECT wr;
    GetWindowRect(h, &wr);
    RECT vb = VisibleBounds(h);
    int dl = vb.left - wr.left;
    int dt = vb.top - wr.top;
    int dr = wr.right - vb.right;
    int db = wr.bottom - vb.bottom;

    int x = zone.left - dl;
    int y = zone.top - dt;
    int w = RW(zone) + dl + dr;
    int ht = RH(zone) + dt + db;
    if (w < 32) w = 32;
    if (ht < 32) ht = 32;

    // SWP_NOSENDCHANGING is the key: Chromium / many fullscreen apps validate and
    // rewrite their bounds inside WM_WINDOWPOSCHANGING. Skipping that notification
    // lets the resize through while the app still believes it is fullscreen.
    UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING;
    BOOL ok;
    SetLastError(0);
    if (g_set.coverTaskbar) {
        ok = SetWindowPos(h, HWND_TOPMOST, x, y, w, ht, flags);
        r.topmost = true;
    } else {
        ok = SetWindowPos(h, nullptr, x, y, w, ht, flags | SWP_NOZORDER);
    }
    DWORD werr = ok ? 0 : GetLastError();
    if (!ok && werr == ERROR_ACCESS_DENIED) {
        // UIPI: an elevated app can not be moved by a non-elevated process. Back off
        // for a while so we do not hammer it (and the status line) every few seconds.
        IgnoreFor(h, 60000);
    }

    RECT after = VisibleBounds(h);
    bool good = RNear(after, zone, 8);

    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    wstring exe = ExecNameOf(pid);
    if (exe.empty()) exe = L"窗口";

    if (!good) {
        if (!SelfElevated() && ProcElevated(pid))
            SetStatus2(T(L"无法约束 ", L"Cannot confine ") + exe +
                       T(L"：它以管理员权限运行，请用管理员身份启动 ZoneFull",
                         L": it runs elevated, restart ZoneFull as administrator"));
        else
            SetStatus2(T(L"无法约束 ", L"Cannot confine ") + exe +
                       T(L"：该程序拒绝改变窗口尺寸", L": the window refuses to resize"));
        return false;
    }

    for (int zi = 0; zi < (int)g_mons.size(); zi++) {
        for (int k = 0; k < (int)g_mons[zi].zones.size(); k++) {
            if (RNear(g_mons[zi].zones[k], zone, 2)) {
                SetStatus2(T(L"已将 ", L"Confined ") + exe + T(L" 限制在 ", L" to ") + ZoneIndexName(k));
                return true;
            }
        }
    }
    SetStatus2(T(L"已将 ", L"Confined ") + exe + T(L" 限制到分区", L" to a zone"));
    return true;
}

void ReleaseWin(HWND h) {
    map<HWND, Rec>::iterator it = s_rec.find(h);
    if (it == s_rec.end()) return;
    if (it->second.applied && it->second.topmost && IsWindow(h))
        SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    it->second.applied = false;
    it->second.retries = 0;
    it->second.topmost = false;
}

wstring ProcKey(HWND h) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    wstring n = ExecNameOf(pid);
    for (size_t i = 0; i < n.size(); i++) n[i] = (wchar_t)towlower(n[i]);
    return n;
}

int ZoneAt(MonState* ms, POINT p) {
    for (int i = 0; i < (int)ms->zones.size(); i++)
        if (PtInRect(&ms->zones[i], p)) return i;
    return -1;
}

int PickZone(HWND h, MonState* ms, const RECT& vb) {
    // 1) where the window was before it took over the screen
    map<HWND, Rec>::iterator it = s_rec.find(h);
    if (it != s_rec.end() && it->second.haveNormal) {
        int i = ZoneAt(ms, RCen(it->second.normal));
        if (i >= 0) return i;
    }
    // 2) cursor (needed for F11 and for windows born fullscreen, e.g. OBS projectors)
    POINT cur;
    GetCursorPos(&cur);
    if (PtInRect(&ms->info.rc, cur)) {
        int i = ZoneAt(ms, cur);
        if (i >= 0) return i;
    }
    // 3) remember what this program used last time
    map<wstring, int>::iterator pz = s_procZone.find(ProcKey(h));
    if (pz != s_procZone.end() && pz->second >= 0 && pz->second < (int)ms->zones.size()) return pz->second;
    return -1;
}

void TryConstrain(HWND h, MonState* ms, const RECT& vb, bool quiet = false) {
    map<HWND, u64>::iterator ig = s_ignore.find(h);
    if (ig != s_ignore.end() && ig->second > GetTickCount64()) return;

    int zi = PickZone(h, ms, vb);
    if (zi < 0) {
        if (!quiet)
            SetStatus2(T(L"不知道该放进哪个区域：把鼠标移到目标区域后再全屏，或按 Ctrl+Alt+1~9 指定",
                         L"No target zone: move the pointer into a zone first, or press Ctrl+Alt+1~9"));
        return;
    }
    s_procZone[ProcKey(h)] = zi;

    map<HWND, Rec>::iterator it = s_rec.find(h);
    if (it != s_rec.end() && it->second.applied && RNear(it->second.zone, ms->zones[zi], 2)) {
        if (RNear(vb, it->second.zone, 8)) return;  // already stable inside zone
    }

    RECT zone = ms->zones[zi];
    Rec& r = s_rec[h];
    if (!r.haveNormal) {
        r.normal = zone;
        r.haveNormal = true;
    }
    r.zone = zone;
    r.applied = true;
    if (!ApplyRect(h, zone, r)) {
        if (++r.retries > 10) {
            r.applied = false;
            IgnoreFor(h, 5000);
            SetStatus2(T(L"无法约束该窗口（可能是独占全屏），请在程序内改用「无边框窗口」模式",
                         L"Cannot confine it (likely exclusive fullscreen) - use borderless mode instead"));
        }
    } else {
        r.retries = 0;
    }
}

void Watchdog(HWND h) {
    map<HWND, Rec>::iterator it = s_rec.find(h);
    if (it == s_rec.end()) return;
    Rec& r = it->second;
    if (!r.applied) return;
    if (!IsWindow(h) || IsIconic(h)) {
        r.applied = false;
        return;
    }
    map<HWND, u64>::iterator ig = s_ignore.find(h);
    if (ig != s_ignore.end() && ig->second > GetTickCount64()) return;

    MonState* ms = MonByHmon(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST));
    if (!ms) return;

    // keep it above the taskbar only while it is the active window, so alt-tabbing
    // does not leave a floating, always-on-top window behind
    if (g_set.coverTaskbar) {
        HWND fg = GetForegroundWindow();
        if (fg) fg = GetAncestor(fg, GA_ROOT);
        bool isFg = (fg == h);
        if (isFg && !r.topmost) {
            SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            r.topmost = true;
        } else if (!isFg && r.topmost) {
            SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            r.topmost = false;
        }
    }

    RECT vb = VisibleBounds(h);
    if (RNear(vb, r.zone, 4)) {
        r.retries = 0;
        return;
    }
    if (IsTakeover(h, vb, ms)) {
        if (++r.retries > 24) {
            r.applied = false;
            IgnoreFor(h, 5000);
            SetStatus2(T(L"该窗口反复抢回全屏，已放弃约束", L"The window keeps taking the screen back - gave up"));
            return;
        }
        ApplyRect(h, r.zone, r);
    } else {
        ReleaseWin(h);
    }
}

void SnapWindow(HWND h) {
    if (!h || !IsWindow(h) || IsIconic(h) || IsOwnProc(h)) return;
    MonState* ms = MonByHmon(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST));
    if (!ms) return;
    RECT vb = VisibleBounds(h);
    POINT p = RCen(vb);
    int zi = -1;
    for (int i = 0; i < (int)ms->zones.size(); i++)
        if (PtInRect(&ms->zones[i], p)) {
            zi = i;
            break;
        }
    if (zi < 0) return;
    RECT zone = ms->zones[zi];
    Rec& r = s_rec[h];
    r.normal = zone;
    r.haveNormal = true;
    r.zone = zone;
    r.applied = true;
    ApplyRect(h, zone, r);
}

BOOL CALLBACK SweepProc(HWND h, LPARAM) {
    // cheap filters first so the 3x/second sweep stays invisible in task manager
    if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
    if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    if (GetWindow(h, GW_OWNER) != nullptr) return TRUE;
    if (!Eligible(h)) return TRUE;
    MonState* ms = MonByHmon(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST));
    if (!ms) return TRUE;
    RECT vb = VisibleBounds(h);
    if (IsTakeover(h, vb, ms)) TryConstrain(h, ms, vb, true);
    return TRUE;
}

void CALLBACK WinEventProc(HWINEVENTHOOK, DWORD ev, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD) {
    if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF) return;
    if (ev == EVENT_SYSTEM_MOVESIZESTART) {
        if (s_notify) PostMessage(s_notify, WM_APP_WAKE, 1, 0);
    } else if (ev == EVENT_SYSTEM_MOVESIZEEND) {
        if (s_notify) PostMessage(s_notify, WM_APP_WAKE, 2, (LPARAM)hwnd);
    }
}

}  // namespace

void RefreshIdleStatus() {
    if (!s_enabled)
        SetStatus2(T(L"已暂停", L"Paused"));
    else if (!SelfElevated())
        SetStatus2(T(L"运行中（普通权限）· 管理员程序无法被约束，可点左下角「以管理员身份重启」",
                     L"Running (not elevated) - elevated apps cannot be confined; use Restart as admin"));
    else
        SetStatus2(T(L"运行中 · 正在以管理员身份运行", L"Running as administrator"));
}

void Attach(HWND notify) {
    s_notify = notify;
    if (!s_hook)
        s_hook = SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, nullptr, WinEventProc, 0,
                                 0, WINEVENT_OUTOFCONTEXT);
    s_enabled = g_set.enabled;
    RefreshIdleStatus();
}

void Detach() {
    if (s_hook) {
        UnhookWinEvent(s_hook);
        s_hook = nullptr;
    }
    ForgetAll();
    s_notify = nullptr;
}

bool Enabled() { return s_enabled; }

void SetEnabled(bool on) {
    g_set.enabled = on;
    s_enabled = on;
    if (!on) {
        ForgetAll();
        overlay::Hide();
        SetStatus2(T(L"已暂停", L"Paused"));
    } else {
        SetStatus2(T(L"运行中 · 把窗口拖进区域后全屏即可", L"Running - drag a window into a zone, then fullscreen it"));
    }
}

void ForgetAll() {
    vector<HWND> hs;
    for (map<HWND, Rec>::iterator it = s_rec.begin(); it != s_rec.end(); ++it) hs.push_back(it->first);
    for (size_t i = 0; i < hs.size(); i++) ReleaseWin(hs[i]);
    s_rec.clear();
    s_ignore.clear();
}

void Poll() {
    if (!s_enabled) return;
    s_tick++;

    for (map<HWND, u64>::iterator it = s_ignore.begin(); it != s_ignore.end();) {
        if (it->second < GetTickCount64())
            it = s_ignore.erase(it);
        else
            ++it;
    }

    HWND fg = GetForegroundWindow();
    if (Eligible(fg)) {
        MonState* ms = MonByHmon(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST));
        if (ms) {
            RECT vb = VisibleBounds(fg);
            if (IsTakeover(fg, vb, ms)) {
                TryConstrain(fg, ms, vb);
            } else if (RW(vb) > 60 && RH(vb) > 60) {
                Rec& r = s_rec[fg];
                r.normal = vb;
                r.haveNormal = true;
            }
        }
    }

    // every ~360 ms look at *all* top level windows: OBS style projectors are created
    // already fullscreen and may never become the foreground window first
    if ((s_tick % 4) == 0) EnumWindows(SweepProc, 0);

    vector<HWND> keys;
    for (map<HWND, Rec>::iterator it = s_rec.begin(); it != s_rec.end(); ++it) keys.push_back(it->first);
    for (size_t i = 0; i < keys.size(); i++) {
        if (!IsWindow(keys[i])) {
            s_rec.erase(keys[i]);
            continue;
        }
        Watchdog(keys[i]);
    }
}

void HookMsg(UINT, WPARAM wp, LPARAM lp) {
    if (wp == 1) {
        if (s_enabled && g_set.showOverlay) overlay::Show(0);
    } else if (wp == 2) {
        HWND h = (HWND)lp;
        if (s_enabled && g_set.snapOnDrop) SnapWindow(h);
        overlay::Hide();
    }
    if (s_enabled) Poll();
}

void ReleaseForeground() {
    HWND fg = GetForegroundWindow();
    if (!fg || IsOwnProc(fg)) return;
    ReleaseWin(fg);
    IgnoreFor(fg, 15000);
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    SetStatus2(T(L"已解除 ", L"Released ") + ExecNameOf(pid) +
               T(L" 的分区约束（15 秒内不再拦截）", L" from its zone (ignored for 15 s)"));
}

void SnapForegroundToZone(int idx) {
    HWND fg = GetForegroundWindow();
    if (!fg || IsOwnProc(fg)) return;
    MonState* ms = MonByHmon(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST));
    if (!ms) return;
    MonState* ms2 = MonByHmon(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST));
    if (idx < 0 || idx >= (int)ms2->zones.size()) return;
    RECT zone = ms2->zones[idx];
    Rec& r = s_rec[fg];
    r.haveNormal = true;
    r.normal = zone;
    r.zone = zone;
    r.applied = true;
    ApplyRect(fg, zone, r);
}

bool Elevated() { return SelfElevated(); }

void RestartElevated() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"runas";
    sei.lpFile = exe;
    sei.lpParameters = L"--after-elevate";
    sei.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&sei)) {
        g_exiting = true;
        if (g_mainWnd) PostMessage(g_mainWnd, WM_CLOSE, 0, 0);
    } else {
        SetStatus2(T(L"提权被取消（UAC 未确认）", L"Elevation cancelled"));
    }
}

wstring Status() { return s_status; }
void SetStatus(const wstring& s) { SetStatus2(s); }

}  // namespace engine
