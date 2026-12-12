#pragma once
#include "gfx.h"
#include <string>
namespace safari {
inline std::wstring appearance = L"System";
inline constexpr int compassResource(bool light) { return light ? 101 : 102; }
inline HICON compassIcon(int size, bool light) {
    return (HICON)LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(compassResource(light)),
        IMAGE_ICON,size,size,LR_SHARED);
}
inline void refreshWindowIcons(HWND hwnd) {
    UINT dpi=GetDpiForWindow(hwnd);
    auto big=compassIcon(GetSystemMetricsForDpi(SM_CXICON,dpi),colors::light);
    auto small=compassIcon(GetSystemMetricsForDpi(SM_CXSMICON,dpi),colors::light);
    if (big) SendMessageW(hwnd,WM_SETICON,ICON_BIG,(LPARAM)big);
    if (small) SendMessageW(hwnd,WM_SETICON,ICON_SMALL,(LPARAM)small);
}
inline void applyAppearance() {
    DWORD value=0, bytes=sizeof(value);
    if (appearance==L"System")
        RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&value,&bytes);
    colors::apply(appearance==L"Light" || (appearance==L"System" && value==1));
}
inline std::string themed(std::string html) {
    if (!colors::light) return html;
    auto end=html.find("</head>");
    if (end!=std::string::npos) html.insert(end,R"CSS(<style>
        :root{color-scheme:light}
        html,body{background:#f5f5f7!important;color:#1d1d1f!important}
        body{background:radial-gradient(ellipse at 14% 0%,#e0f3f6,transparent 59%),radial-gradient(ellipse at 95% 0%,#e4e5fb,transparent 58%),#f5f5f7!important}
        .group,.container,.card,.privacy,.sidebar,.toolbar,.header,.settings-window,.window,.tab-btn.active,.download-item,input,select,textarea,option{color:#202026!important;background:#fff!important;border-color:#d8d8df!important}
        .container{background:transparent!important}
        h1,h2,h3,.app-title,.fav,.label,.priv-title,.tab-btn,.tab-btn:hover,.title,.file-name,.name,.section-title{color:#1d1d1f!important}
        .desc,.app-sub,.priv-sub,.engine,.subtitle,.status,.empty,.filename{color:#565661!important}
        .row,.group,.header{border-color:#dedee4!important}
        .tab-btn:hover{background:#e7e7ec!important}
        .icon{color:#fff}
    </style>)CSS");
    return html;
}
}
