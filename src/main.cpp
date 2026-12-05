// main.cpp - entry point, tray icon, hotkeys, message loop
#include "app.h"

using namespace Gdiplus;

static NOTIFYICONDATAW g_nid;
static bool g_tray = false;
static ULONG_PTR g_gdipToken = 0;

static void PushIcoImage(vector<BYTE>& out, Bitmap& bmp, int size) {
    BitmapData bd;
    Rect rc(0, 0, size, size);
    bmp.LockBits(&rc, ImageLockModeRead, PixelFormat32bppARGB, &bd);
    BITMAPINFOHEADER bih;
    ZeroMemory(&bih, sizeof(bih));
    bih.biSize = sizeof(bih);
    bih.biWidth = size;
    bih.biHeight = size * 2;
    bih.biPlanes = 1;
    bih.biBitCount = 32;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = size * size * 4;
    out.insert(out.end(), (BYTE*)&bih, (BYTE*)&bih + sizeof(bih));
    for (int y = size - 1; y >= 0; y--) {
        BYTE* row = (BYTE*)bd.Scan0 + y * bd.Stride;
        out.insert(out.end(), row, row + size * 4);
    }
    // AND mask (1bpp, rows padded to 4 bytes) for renderers that ignore the alpha channel
    int rowBytes = ((size + 31) / 32) * 4;
    for (int y = size - 1; y >= 0; y--) {
        vector<BYTE> line(rowBytes, 0);
        BYTE* row = (BYTE*)bd.Scan0 + y * bd.Stride;
        for (int x = 0; x < size; x++) {
            if (row[x * 4 + 3] < 128) line[x / 8] |= (BYTE)(0x80 >> (x % 8));
        }
        out.insert(out.end(), line.begin(), line.end());
    }
    bmp.UnlockBits(&bd);
}

static int EncoderClsid(const wchar_t* mime, CLSID* clsid) {
    UINT num = 0, size = 0;
    if (GetImageEncodersSize(&num, &size) != Ok || size == 0) return -1;
    vector<BYTE> buf(size);
    ImageCodecInfo* info = (ImageCodecInfo*)buf.data();
    if (GetImageEncoders(num, size, info) != Ok) return -1;
    for (UINT i = 0; i < num; i++) {
        if (wcscmp(info[i].MimeType, mime) == 0) {
            *clsid = info[i].Clsid;
            return (int)i;
        }
    }
    return -1;
}

// PNG payload for big sizes: same pixels, ~1/10 the bytes of a 32bpp BMP
static bool PushPngImage(vector<BYTE>& out, Bitmap& bmp) {
    CLSID clsid;
    if (EncoderClsid(L"image/png", &clsid) < 0) return false;
    IStream* st = nullptr;
    if (CreateStreamOnHGlobal(nullptr, TRUE, &st) != S_OK) return false;
    if (bmp.Save(st, &clsid, nullptr) != Ok) {
        st->Release();
        return false;
    }
    STATSTG ss;
    ZeroMemory(&ss, sizeof(ss));
    if (FAILED(st->Stat(&ss, STATFLAG_NONAME))) {
        st->Release();
        return false;
    }
    out.resize((size_t)ss.cbSize.QuadPart);
    LARGE_INTEGER zero;
    zero.QuadPart = 0;
    st->Seek(zero, STREAM_SEEK_SET, nullptr);
    ULONG got = 0;
    HRESULT hr = st->Read(out.data(), (ULONG)out.size(), &got);
    st->Release();
    return SUCCEEDED(hr) && got == out.size();
}

bool WriteIcoFile(const wchar_t* path) {
    const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 96, 128};
    const int n = 9;
    DWORD accent = kThemes[1].accent;  // brand blue, independent of the user's theme

    vector<vector<BYTE>> blobs;
    for (int i = 0; i < n; i++) {
        Bitmap bmp(sizes[i], sizes[i], PixelFormat32bppARGB);
        {
            Graphics g(&bmp);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(PixelOffsetModeHalf);
            DrawAppGlyph(g, 0, 0, (float)sizes[i], accent, accent);
        }
        vector<BYTE> blob;
        // PNG entries keep every size while shrinking the resource ~5x; small sizes
        // stay 32bpp BMP so old shell code paths are happy.
        if (sizes[i] < 64 || !PushPngImage(blob, bmp)) PushIcoImage(blob, bmp, sizes[i]);
        blobs.push_back(blob);
    }

    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BYTE dir[6] = {0, 0, 1, 0, (BYTE)n, 0};
    WriteFile(f, dir, 6, &written, nullptr);
    DWORD off = 6 + 16 * n;
    for (int i = 0; i < n; i++) {
        BYTE e[16];
        ZeroMemory(e, sizeof(e));
        e[0] = (BYTE)(sizes[i] >= 256 ? 0 : sizes[i]);
        e[1] = e[0];
        e[4] = 1;
        e[6] = 32;
        DWORD bytes = (DWORD)blobs[i].size();
        memcpy(e + 8, &bytes, 4);
        memcpy(e + 12, &off, 4);
        WriteFile(f, e, 16, &written, nullptr);
        off += bytes;
    }
    for (int i = 0; i < n; i++) WriteFile(f, blobs[i].data(), (DWORD)blobs[i].size(), &written, nullptr);
    CloseHandle(f);
    return true;
}

HICON MakeAppIcon(int size) {
    if (size < 8) size = 8;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HICON icon = nullptr;
    if (color) {
        HGDIOBJ old = SelectObject(mem, color);
        {
            Bitmap bmp(size, size, size * 4, PixelFormat32bppPARGB, (BYTE*)bits);
            Graphics g(&bmp);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.Clear(Color(0, 0, 0, 0));
            DrawAppGlyph(g, 0.5f, 0.5f, (float)size - 1.0f, g_theme.accent, g_theme.card2);
        }
        SelectObject(mem, old);

        HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
        ICONINFO ii;
        ZeroMemory(&ii, sizeof(ii));
        ii.fIcon = TRUE;
        ii.hbmMask = mask;
        ii.hbmColor = color;
        icon = CreateIconIndirect(&ii);
        if (mask) DeleteObject(mask);
        DeleteObject(color);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return icon;
}

void TrayInit(HWND h) {
    if (g_tray) return;
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = h;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_APP_TRAY;
    g_nid.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_SHARED);
    if (!g_nid.hIcon) g_nid.hIcon = MakeAppIcon(16);
    wcscpy_s(g_nid.szTip, L"ZoneFull");
    g_tray = Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE;
}

void TrayDestroy() {
    if (!g_tray) return;
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    g_tray = false;
}

void TrayUpdateTip() {
    if (!g_tray) return;
    wstring tip = L"ZoneFull · ";
    tip += engine::Enabled() ? T(L"分区全屏运行中", L"running") : T(L"已暂停", L"paused");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    g_nid.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void ShowTrayMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 9101, T(L"打开主界面", L"Open ZoneFull"));
    AppendMenuW(m, MF_STRING | (engine::Enabled() ? MF_CHECKED : 0), 9102,
                T(L"启用分区全屏", L"Enable zone fullscreen"));
    AppendMenuW(m, MF_STRING, 9103, T(L"显示区域提示  (Ctrl+Alt+Z)", L"Show zones  (Ctrl+Alt+Z)"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 9105, T(L"编辑布局...", L"Edit layout..."));
    if (!engine::Elevated()) AppendMenuW(m, MF_STRING, 9106, T(L"以管理员身份重新启动", L"Restart as administrator"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 9104, T(L"退出", L"Exit"));
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(g_mainWnd);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, p.x, p.y, 0, g_mainWnd, nullptr);
    DestroyMenu(m);
    if (cmd == 9101) {
        ui::Show(true);
    } else if (cmd == 9102) {
        engine::SetEnabled(!engine::Enabled());
        g_set.enabled = engine::Enabled();
        SaveSettings();
        ui::SyncEnabledUi();
        TrayUpdateTip();
    } else if (cmd == 9103) {
        if (overlay::Visible())
            overlay::Hide();
        else
            overlay::Show(4000);
    } else if (cmd == 9105) {
        ui::Show(true);
        ui::OpenEditor();
    } else if (cmd == 9106) {
        engine::RestartElevated();
    } else if (cmd == 9104) {
        g_exiting = true;
        DestroyWindow(g_mainWnd);
    }
}

int g_hotkeyFails = 0;
bool g_snapModTaken = false;
HkInfo g_hkText;

// order matters: index is what the picker stores
const UINT kSnapMods[6] = {MOD_CONTROL | MOD_ALT,          MOD_CONTROL | MOD_SHIFT,
                           MOD_ALT | MOD_SHIFT,            MOD_CONTROL | MOD_ALT | MOD_SHIFT,
                           MOD_CONTROL,                    MOD_ALT};

struct Cand {
    UINT mods;
    UINT vk;
};

static wstring KeyName(UINT mods, UINT vk) {
    wstring s;
    if (mods & MOD_CONTROL) s += L"Ctrl+";
    if (mods & MOD_ALT) s += L"Alt+";
    if (mods & MOD_SHIFT) s += L"Shift+";
    if (vk >= 'A' && vk <= 'Z') s += (wchar_t)vk;
    else if (vk >= '0' && vk <= '9') s += (wchar_t)vk;
    else if (vk >= VK_F1 && vk <= VK_F12) {
        wchar_t b[8];
        wsprintfW(b, L"F%d", (int)(vk - VK_F1 + 1));
        s += b;
    } else if (vk == VK_SPACE) s += L"Space";
    else if (vk == VK_OEM_3) s += L"`";
    else if (vk == VK_OEM_MINUS) s += L"-";
    else if (vk == VK_OEM_PLUS) s += L"=";
    else if (vk == VK_OEM_4) s += L"[";
    else if (vk == VK_OEM_6) s += L"]";
    else if (vk == VK_OEM_1) s += L";";
    else if (vk == VK_OEM_7) s += L"'";
    else if (vk == VK_OEM_COMMA) s += L",";
    else if (vk == VK_OEM_PERIOD) s += L".";
    else if (vk == VK_OEM_2) s += L"/";
    else {
        wchar_t b[16];
        wsprintfW(b, L"VK%02X", vk);
        s += b;
    }
    return s;
}

static bool TryBind(HWND h, int id, const Cand* c, int n, UINT* om, UINT* ov) {
    for (int i = 0; i < n; i++) {
        if (RegisterHotKey(h, id, c[i].mods | MOD_NOREPEAT, c[i].vk)) {
            *om = c[i].mods;
            *ov = c[i].vk;
            return true;
        }
    }
    return false;
}

void HotkeysRegister(HWND h) {
    g_hotkeyFails = 0;
    UINT m = 0, v = 0;

    Cand showC[] = {{g_set.hkShowMods, g_set.hkShowVk},
                    {MOD_CONTROL | MOD_ALT, 'Z'},
                    {MOD_CONTROL | MOD_ALT | MOD_SHIFT, 'Z'},
                    {MOD_CONTROL | MOD_ALT, 'Q'}};
    if (TryBind(h, 1, showC, 4, &m, &v)) g_hkText.showZones = KeyName(m, v);
    else {
        g_hkText.showZones = L"未绑定";
        g_hotkeyFails++;
    }

    Cand relC[] = {{g_set.hkRelMods, g_set.hkRelVk},
                   {MOD_CONTROL | MOD_ALT, 'F'},
                   {MOD_CONTROL | MOD_ALT | MOD_SHIFT, 'F'}};
    if (TryBind(h, 11, relC, 3, &m, &v)) g_hkText.release = KeyName(m, v);
    else {
        g_hkText.release = L"未绑定";
        g_hotkeyFails++;
    }

    Cand togC[] = {{g_set.hkTogMods, g_set.hkTogVk},
                   {MOD_CONTROL | MOD_ALT, 'E'},
                   {MOD_CONTROL | MOD_ALT | MOD_SHIFT, 'E'}};
    if (TryBind(h, 12, togC, 3, &m, &v)) g_hkText.toggle = KeyName(m, v);
    else {
        g_hkText.toggle = L"未绑定";
        g_hotkeyFails++;
    }

    // snap 1..9 : the prefix is user configurable, the digits are fixed.
    // If the chosen prefix is taken we fall back to the alternatives and say so.
    UINT sm = 0;
    g_snapModTaken = false;
    UINT tryOrder[4];
    int nTry = 1;
    tryOrder[0] = g_set.snapMods;
    for (int i = 0; i < 6 && nTry < 4; i++)
        if (kSnapMods[i] != g_set.snapMods) tryOrder[nTry++] = kSnapMods[i];

    for (int t = 0; t < nTry; t++) {
        int ok = 0;
        for (int i = 0; i < 9; i++) {
            Cand c[] = {{tryOrder[t], (UINT)('1' + i)}};
            if (TryBind(h, 2 + i, c, 1, &m, &v)) ok++;
        }
        if (ok == 9) {
            sm = tryOrder[t];
            if (t > 0) g_snapModTaken = true;
            break;
        }
        for (int i = 0; i < 9; i++) UnregisterHotKey(h, 2 + i);
    }
    if (sm) {
        g_hkText.snap = KeyName(sm, '1');
        g_hkText.snap = g_hkText.snap.substr(0, g_hkText.snap.find_last_of(L'+') + 1) + L"1~9";
    } else {
        g_hkText.snap = L"未绑定";
        g_hotkeyFails++;
    }
}

void HotkeysUnregister(HWND h) {
    for (int i = 1; i <= 12; i++) UnregisterHotKey(h, i);
}

static void EnableDpiAwareness() {
    typedef BOOL(WINAPI * PFN_SetCtx)(HANDLE);
    HMODULE u = GetModuleHandleW(L"user32.dll");
    if (!u) return;
    PFN_SetCtx fn = (PFN_SetCtx)GetProcAddress(u, "SetProcessDpiAwarenessContext");
    if (fn) {
        if (fn((HANDLE)-4)) return;  // PER_MONITOR_AWARE_V2
    }
    SetProcessDPIAware();
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int) {
    EnableDpiAwareness();

    bool startHidden = false;
    bool afterElevate = false;
    bool showZones = false;
    wstring iconPath;
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv) {
            for (int i = 1; i < argc; i++) {
                if (wcscmp(argv[i], L"--tray") == 0 || wcscmp(argv[i], L"--min") == 0) startHidden = true;
                if (wcscmp(argv[i], L"--after-elevate") == 0) afterElevate = true;
                if (wcscmp(argv[i], L"--zones") == 0) showZones = true;
                if (wcscmp(argv[i], L"--dump-icons") == 0 && i + 1 < argc) iconPath = argv[i + 1];
            }
            LocalFree(argv);
        }
    }

    if (!iconPath.empty()) {
        GdiplusStartupInput gsiIcon;
        ULONG_PTR tok = 0;
        if (GdiplusStartup(&tok, &gsiIcon, nullptr) != Ok) return 1;
        bool ok = WriteIcoFile(iconPath.c_str());
        GdiplusShutdown(tok);
        return ok ? 0 : 1;
    }

    HANDLE mtx = nullptr;
    for (int attempt = 0; attempt < 60; attempt++) {
        mtx = CreateMutexW(nullptr, TRUE, L"ZoneFull.SingleInstance.v1");
        if (mtx && GetLastError() != ERROR_ALREADY_EXISTS) break;
        if (mtx) {
            CloseHandle(mtx);
            mtx = nullptr;
        }
        if (!afterElevate) {
            HWND other = FindWindowW(L"ZF_Main", nullptr);
            if (other) {
                ShowWindow(other, SW_SHOW);
                SetForegroundWindow(other);
                PostMessage(other, WM_APP_HOTKEY + 100, 0, 0);
            }
            return 0;
        }
        Sleep(100);  // an elevated copy is coming up: wait for the old instance to go away
    }

    GdiplusStartupInput gsi;
    if (GdiplusStartup(&g_gdipToken, &gsi, nullptr) != Ok) return 0;

    LoadSettings();
    g_lang = g_set.lang;
    ApplyTheme(g_set.theme);
    RebuildMonitorStates();

    if (g_set.startMinimized) startHidden = true;

    ui::Create();
    g_mainWnd = ui::Wnd();
    if (!g_mainWnd) return 0;

    TrayInit(g_mainWnd);
    if (!g_set.trayIcon) TrayDestroy();
    HotkeysRegister(g_mainWnd);
    engine::Attach(g_mainWnd);
    TrayUpdateTip();
    if (g_hotkeyFails > 0) {
        wchar_t msg[128];
        wsprintfW(msg, T(L"%d 个热键已被其他程序占用，可改用托盘菜单操作",
                         L"%d hotkeys are taken by other apps - use the tray menu instead"), g_hotkeyFails);
        engine::SetStatus(msg);
    }
    ui::Repaint();

    if (startHidden) ShowWindow(g_mainWnd, SW_HIDE);

    if (showZones) overlay::Show(5000);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    HotkeysUnregister(g_mainWnd);
    engine::Detach();
    TrayDestroy();
    SaveSettings();
    GdiplusShutdown(g_gdipToken);
    if (mtx) CloseHandle(mtx);
    return 0;
}
