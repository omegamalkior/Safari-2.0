#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include "browser.h"
#include "util.h"
#include "drive.h"
#include <filesystem>
#include <vector>

// Only this process and its own children inherit the portable paths.
static bool initPortableData() {
    namespace fs = std::filesystem;
    std::vector<wchar_t> buffer(32768);
    auto n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!n || n >= buffer.size()) return false;
    auto root = fs::path(buffer.data()).parent_path();
    // Installed-binary checks must never use the user's portable data.
    if (GetEnvironmentVariableW(L"SAFARI2_SILENT_TEST", nullptr, 0) &&
        !GetEnvironmentVariableW(L"SAFARI2_TEST_PORTABLE", nullptr, 0)) {
        auto temp = safari::drive::env(L"TEMP");
        return fs::path(temp).is_absolute() && temp == safari::drive::env(L"LOCALAPPDATA")
            && temp == safari::drive::env(L"APPDATA") && temp == safari::drive::env(L"USERPROFILE");
    }
    auto data = root / L"AppData";
    auto redirect = [&](const wchar_t* name, const wchar_t* sub) {
        auto folder = data / sub;
        std::error_code ec;
        fs::create_directories(folder, ec);
        return !ec && SetEnvironmentVariableW(name, folder.c_str());
    };
    return redirect(L"LOCALAPPDATA", L"Local") && redirect(L"LOCALAPPDATALOW", L"LocalLow")
        && redirect(L"APPDATA", L"Roaming")
        // WinCairo also constructs some cache paths directly from USERPROFILE.
        && SetEnvironmentVariableW(L"USERPROFILE", root.c_str());
}

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

static safari::Browser* g_browser = nullptr;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCCALCSIZE: {
        if (wParam == TRUE) {
            if (IsZoomed(hwnd)) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                HMONITOR hMonitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi = { sizeof(mi) };
                if (GetMonitorInfoW(hMonitor, &mi)) {
                    params->rgrc[0] = mi.rcWork;
                }
            }
            return 0;
        }
        return 0;
    }

    case WM_GETMINMAXINFO: {
        auto* bounds=reinterpret_cast<MINMAXINFO*>(lParam);
        bounds->ptMinTrackSize={720,420};
        return 0;
    }
    case WM_NCHITTEST: {
        POINT screenPt{ (short)LOWORD(lParam), (short)HIWORD(lParam) };
        POINT clientPt = screenPt;
        ScreenToClient(hwnd, &clientPt);

        if (!IsZoomed(hwnd) && !(g_browser && g_browser->fullScreen())) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            int border = 6;
            if (clientPt.y < border && clientPt.x < border) return HTTOPLEFT;
            if (clientPt.y < border && clientPt.x >= rc.right - border) return HTTOPRIGHT;
            if (clientPt.y >= rc.bottom - border && clientPt.x < border) return HTBOTTOMLEFT;
            if (clientPt.y >= rc.bottom - border && clientPt.x >= rc.right - border) return HTBOTTOMRIGHT;
            if (clientPt.y < border) return HTTOP;
            if (clientPt.y >= rc.bottom - border) return HTBOTTOM;
            if (clientPt.x < border) return HTLEFT;
            if (clientPt.x >= rc.right - border) return HTRIGHT;
        }

        if (g_browser) {
            if (g_browser->isHitInteractive(clientPt)) {
                return HTCLIENT;
            }
            if (clientPt.y < 50 && !g_browser->fullScreen()) {
                return HTCAPTION;
            }
        }
        return HTCLIENT;
    }

    case WM_CREATE: {
        // Enable Immersive Dark Mode on Windows 10/11
        BOOL darkMode = TRUE;
        DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &darkMode, sizeof(darkMode));

        // Extend frame into client area to remove Windows titlebar
        MARGINS margins = { 0, 0, 1, 0 };
        DwmExtendFrameIntoClientArea(hwnd, &margins);

        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);

        g_browser = new safari::Browser();
        if (!g_browser->initialize(hwnd)) {
            delete g_browser;
            g_browser=nullptr;
            if (!GetEnvironmentVariableW(L"SAFARI2_SILENT_TEST",nullptr,0))
                MessageBoxW(hwnd, L"Failed to initialize Safari 2.0 WebKit engine.", L"Safari 2.0", MB_ICONERROR);
            return -1;
        }
        return 0;
    }

    case WM_SIZE:
        if (g_browser) {
            g_browser->handleResize();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (g_browser) {
            g_browser->paint(hdc);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_CAPTURECHANGED:
        if (g_browser) g_browser->cancelWindowPress();
        InvalidateRect(hwnd,nullptr,FALSE);
        break;
    case WM_ACTIVATE:
        InvalidateRect(hwnd,nullptr,FALSE);
        break;
    case WM_MOUSEMOVE: {
        POINT pt{ (short)LOWORD(lParam), (short)HIWORD(lParam) };
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        if (g_browser) {
            g_browser->onMouseMove(pt);
        }
        return 0;
    }

    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
        if(g_browser)g_browser->onSecondaryClick({(short)LOWORD(lParam),(short)HIWORD(lParam)},msg==WM_MBUTTONUP);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt{ (short)LOWORD(lParam), (short)HIWORD(lParam) };
        if (g_browser) {
            g_browser->onMouseDown(pt);
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        POINT pt{ (short)LOWORD(lParam), (short)HIWORD(lParam) };
        if (g_browser) {
            g_browser->onMouseUp(pt);
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        if (g_browser) {
            g_browser->onMouseLeave();
        }
        return 0;

    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        if (g_browser) {
            POINT p{(short)LOWORD(lParam),(short)HIWORD(lParam)};
            ScreenToClient(hwnd,&p);
            if (msg==WM_MOUSEWHEEL && g_browser->scrollSidebar(p,GET_WHEEL_DELTA_WPARAM(wParam))) return 0;
            HWND hChild = g_browser->activeWebViewHwnd();
            if (hChild && IsWindow(hChild)) {
                SendMessageW(hChild, msg, wParam, lParam);
                return 0;
            }
        }
        break;
    }

    case WM_SETCURSOR: {
        if (g_browser && g_browser->onSetCursor()) {
            return TRUE;
        }
        break;
    }

    case WM_KEYDOWN:
        if (g_browser && g_browser->onKeyDown(wParam)) {
            return 0;
        }
        break;

    case WM_COMMAND:
        if (g_browser && HIWORD(wParam)==EN_CHANGE) g_browser->searchChanged(reinterpret_cast<HWND>(lParam));
        break;
    case WM_CTLCOLOREDIT: {
        HDC hdcEdit = (HDC)wParam;
        SetTextColor(hdcEdit, safari::colors::light ? RGB(29,29,31) : RGB(255,255,255));
        SetBkColor(hdcEdit, safari::colors::light ? RGB(255,255,255) : RGB(28,28,30));
        static HBRUSH s_editBrush = CreateSolidBrush(RGB(28, 28, 30));
        return (LRESULT)(safari::colors::light ? GetStockObject(WHITE_BRUSH) : s_editBrush);
    }

    case WM_DPICHANGED: {
        const auto* r=reinterpret_cast<const RECT*>(lParam);
        if (!g_browser || !g_browser->fullScreen())
            SetWindowPos(hwnd,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
        safari::refreshWindowIcons(hwnd);
        return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        if (g_browser && safari::appearance==L"System") g_browser->refreshAppearance();
        break;
    case safari::Browser::driveReady:
        if (g_browser) g_browser->collectDrive();
        return 0;
    case WM_TIMER:
        if (wParam == 2005) {
            if (g_browser) g_browser->pollPhone();
            return 0;
        }
        if (wParam == 2004) {
            if (g_browser) g_browser->pollReading();
            return 0;
        }
        if (wParam == 2003) {
            if (g_browser) g_browser->pollDrive();
            return 0;
        }
        if (wParam == 2001) {
            KillTimer(hwnd, 2001);
            if (g_browser && g_browser->isDownloadsPopoverOpen()) {
                g_browser->toggleDownloadsPopover();
            }
            return 0;
        }
        if (wParam == 2002) {
            if (g_browser) {
                g_browser->onProgressTimer();
            }
            return 0;
        }
        break;

    case WM_DESTROY:
        if (g_browser) {
            auto* browser=g_browser;
            g_browser = nullptr;
            delete browser;
        }
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!initPortableData()) return ERROR_PATH_NOT_FOUND;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_FULL);
    safari::initGdiplus();

    // The shell and window both select their best DPI match from the executable.
    safari::applyAppearance();
    HICON hIconBig=safari::compassIcon(GetSystemMetrics(SM_CXICON),safari::colors::light);
    HICON hIconSmall=safari::compassIcon(GetSystemMetrics(SM_CXSMICON),safari::colors::light);

    WNDCLASSEXW wc = { sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"SafariTwoWindowsClass";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = hIconBig;
    wc.hIconSm = hIconSmall;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.style = CS_HREDRAW | CS_VREDRAW;

    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        wc.lpszClassName,
        L"Safari 2.0",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1280, 840,
        nullptr, nullptr, hInstance, nullptr);

    if (!hwnd) {
        safari::shutdownGdiplus();
        MFShutdown();
        CoUninitialize();
        return 1;
    }

    safari::refreshWindowIcons(hwnd);

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (g_browser && (msg.hwnd==hwnd || IsChild(hwnd,msg.hwnd)) &&
            (msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN)) {
            if (msg.wParam==VK_F11 && (msg.lParam & (1L<<30))) continue;
            if (g_browser->onKeyDown(msg.wParam)) continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    safari::shutdownGdiplus();
    MFShutdown();
    CoUninitialize();
    return (int)msg.wParam;
}
