// app.h - global declarations for ZoneFull
#pragma once
#include "common.h"

// -------- messages --------
#define WM_APP_WAKE    (WM_APP + 1)
#define WM_APP_TRAY    (WM_APP + 2)
#define WM_APP_CAPTURED (WM_APP + 170)
#define WM_APP_DD_SEL  (WM_APP + 3)
#define WM_APP_HOTKEY  (WM_APP + 4)
#define WM_APP_STATUS  (WM_APP + 5)

// -------- language --------
extern int g_lang;  // 0 = 中文, 1 = English
#define T(zh, en) (g_lang == 0 ? (zh) : (en))

// -------- theme --------
struct Theme {
    DWORD bg;
    DWORD bg2;
    DWORD card;
    DWORD card2;
    DWORD line;
    DWORD text;
    DWORD muted;
    DWORD accent;
    DWORD onAccent;  // text drawn on top of the accent colour
    DWORD scrim;     // dark wash used by the zone overlay, independent of the theme
    DWORD ok;
    DWORD warn;
    bool light;
};
extern Theme g_theme;

struct ThemeDef {
    const wchar_t* name;
    DWORD accent;
    DWORD onAccent;
    DWORD bg;
    DWORD bg2;
    DWORD card;
    DWORD card2;
    DWORD line;
    DWORD text;
    DWORD muted;
    DWORD scrim;
    bool light;
};
extern const ThemeDef kThemes[3];
extern const int kThemeCount;
extern int g_themeIdx;
void ApplyTheme(int idx);

// -------- monitors --------
struct MonInfo {
    HMONITOR h = 0;
    RECT rc;
    RECT work;
    bool primary = false;
    wstring device;
    wstring friendly;
    UINT dpi = 96;
};
vector<MonInfo> EnumMonitorsNow();
wstring MonDisplayName(const MonInfo& m);

// -------- layout --------
struct Layout {
    wstring name;
    int cols = 2;
    int rows = 2;
    vector<float> cw;
    vector<float> ch;
    vector<int> cell;  // rows*cols, zone id per grid cell; zones may span several cells
    int zones = 0;     // number of distinct zones
    bool custom = false;
};


vector<Layout> Presets();
Layout GridLayout(const wstring& name, int cols, int rows);
void NormalizeLayout(Layout& L);
vector<RECT> ZonesOf(const Layout& L, const RECT& mon);
wstring ZoneLabel(const Layout& L, int idx);
void InitCells(Layout& L);
void RenumberZones(Layout& L);
bool ZoneFracRect(const Layout& L, int z, float& fx1, float& fy1, float& fx2, float& fy2);
bool SplitZoneAt(Layout& L, const RECT& mon, int px, int py);
bool MergeZoneAt(Layout& L, const RECT& mon, int px, int py);
wstring ZoneIndexName(int idx);

// -------- settings --------
struct MonPref {
    int preset = 3;     // index into Presets(), or -1 when this monitor uses a custom layout
    int customIdx = 0;  // index into Settings::customs when preset < 0
};
struct Settings {
    int theme = 1;
    int lang = 0;
    bool enabled = true;
    bool confineMaximize = false;
    bool showOverlay = true;
    bool coverTaskbar = true;
    bool snapOnDrop = false;
    bool trayIcon = true;
    bool autostart = false;
    bool startMinimized = false;
    UINT snapMods = MOD_CONTROL | MOD_ALT;
    UINT hkShowMods = MOD_CONTROL | MOD_ALT;
    UINT hkShowVk = 'Z';
    UINT hkRelMods = MOD_CONTROL | MOD_ALT;
    UINT hkRelVk = 'F';
    UINT hkTogMods = MOD_CONTROL | MOD_ALT;
    UINT hkTogVk = 'E';  // modifier prefix for the "snap to zone N" hotkeys
    RECT winRect;
    map<wstring, MonPref> mons;
    vector<Layout> customs;  // user saved layouts, shared by all monitors
};
extern Settings g_set;

wstring SettingsPath();
void LoadSettings();
void SaveSettings();
void ApplyAutostart(bool on);
bool IsAutostartOn();

// -------- app state --------
struct MonState {
    MonInfo info;
    Layout layout;
    vector<RECT> zones;
};
extern vector<MonState> g_mons;
extern int g_curMon;
extern HWND g_mainWnd;

void RebuildMonitorStates();
MonState* MonByHmon(HMONITOR h);
MonState* MonByPoint(POINT p);

// -------- engine --------
namespace engine {
void Attach(HWND notify);
void Detach();
bool Enabled();
void SetEnabled(bool on);
void Poll();
void HookMsg(UINT msg, WPARAM wp, LPARAM lp);
void ReleaseForeground();
void SnapForegroundToZone(int idx);
void ForgetAll();
wstring Status();
void SetStatus(const wstring& s);
bool Elevated();
void RefreshIdleStatus();
void RestartElevated();
}  // namespace engine

// -------- overlay --------
namespace overlay {
void Show(int autoHideMs);
void Hide();
bool Visible();
void Refresh();
void Tick();
void OnMonitorChange();
}  // namespace overlay

// -------- ui --------
namespace ui {
void Create();
HWND Wnd();
void Show(bool show);
void ToggleVisible();
void Repaint();
void InvalidateLayout();
void OnMonitorsChanged();
void SyncEnabledUi();
void OpenEditor();
void OpenHotkeys();
void NotifyHotkeys();
}  // namespace ui

// -------- misc --------
HICON MakeAppIcon(int size);
void TrayInit(HWND h);
void TrayDestroy();
void TrayUpdateTip();
void ShowTrayMenu();
void HotkeysRegister(HWND h);
void HotkeysUnregister(HWND h);
extern bool g_exiting;

struct HkInfo {
    wstring showZones;
    wstring snap;
    wstring release;
    wstring toggle;
};
extern HkInfo g_hkText;
extern int g_hotkeyFails;
extern bool g_snapModTaken;  // the chosen snap modifier was rejected, a fallback is in use
extern const UINT kSnapMods[6];
