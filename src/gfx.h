#pragma once

#include <windows.h>
#include <unknwn.h>
#include <gdiplus.h>
#include <string>

namespace safari {

namespace colors {
    // macOS Safari Dark Mode Palette
    inline Gdiplus::Color WindowBg(255, 26, 26, 29);          // #1a1a1d
    inline Gdiplus::Color ChromeBg(255, 34, 34, 38);          // #222226
    inline Gdiplus::Color ChromeBorder(255, 48, 48, 54);      // #303036
    inline Gdiplus::Color AddressBg(255, 44, 44, 49);         // #2c2c31
    inline Gdiplus::Color AddressBorder(255, 60, 60, 68);     // #3c3c44
    inline Gdiplus::Color TabActive(255, 54, 54, 61);         // #36363d
    inline Gdiplus::Color TabHover(255, 42, 42, 48);          // #2a2a30
    inline Gdiplus::Color TabInactive(0, 0, 0, 0);            // Transparent
    inline Gdiplus::Color TabBorder(255, 68, 68, 77);         // #44444d
    inline Gdiplus::Color TextPrimary(255, 245, 245, 247);    // #f5f5f7
    inline Gdiplus::Color TextSecondary(255, 142, 142, 147);  // #8e8e93
    inline Gdiplus::Color TextMuted(255, 110, 110, 115);      // #6e6e73
    inline Gdiplus::Color AccentBlue(255, 0, 122, 255);       // #007aff
    inline Gdiplus::Color PopoverBg(255, 38, 38, 43);         // #26262b
    inline Gdiplus::Color PopoverBorder(255, 62, 62, 70);     // #3e3e46
    inline Gdiplus::Color SidebarBg(255, 28, 28, 31);         // #1c1c1f
    inline Gdiplus::Color SidebarBorder(255, 46, 46, 51);     // #2e2e33
    inline Gdiplus::Color SidebarSegment(255, 42, 42, 48);    // #2a2a30
    inline Gdiplus::Color SidebarActiveSeg(255, 58, 58, 66);  // #3a3a42


inline bool light = false;
inline void apply(bool value) {
    light=value;
    WindowBg = light ? Gdiplus::Color(0xffF5F5F7u) : Gdiplus::Color(255, 26, 26, 29);
    ChromeBg = light ? Gdiplus::Color(0xffECECF0u) : Gdiplus::Color(255, 34, 34, 38);
    ChromeBorder = light ? Gdiplus::Color(0xffD2D2D7u) : Gdiplus::Color(255, 48, 48, 54);
    AddressBg = light ? Gdiplus::Color(0xffFFFFFFu) : Gdiplus::Color(255, 44, 44, 49);
    AddressBorder = light ? Gdiplus::Color(0xffDADAE0u) : Gdiplus::Color(255, 60, 60, 68);
    TabActive = light ? Gdiplus::Color(0xffFFFFFFu) : Gdiplus::Color(255, 54, 54, 61);
    TabHover = light ? Gdiplus::Color(0xffE2E2E7u) : Gdiplus::Color(255, 42, 42, 48);
    TabBorder = light ? Gdiplus::Color(0xffD6D6DDu) : Gdiplus::Color(255, 68, 68, 77);
    TextPrimary = light ? Gdiplus::Color(0xff1D1D1Fu) : Gdiplus::Color(255, 245, 245, 247);
    TextSecondary = light ? Gdiplus::Color(0xff51515Au) : Gdiplus::Color(255, 142, 142, 147);
    TextMuted = light ? Gdiplus::Color(0xff62626Du) : Gdiplus::Color(255, 110, 110, 115);
    AccentBlue = light ? Gdiplus::Color(0xff0066D6u) : Gdiplus::Color(255, 0, 122, 255);
    PopoverBg = light ? Gdiplus::Color(0xffFFFFFFu) : Gdiplus::Color(255, 38, 38, 43);
    PopoverBorder = light ? Gdiplus::Color(0xffC8C8CFu) : Gdiplus::Color(255, 62, 62, 70);
    SidebarBg = light ? Gdiplus::Color(0xffF4F4F7u) : Gdiplus::Color(255, 28, 28, 31);
    SidebarBorder = light ? Gdiplus::Color(0xffD9D9DEu) : Gdiplus::Color(255, 46, 46, 51);
    SidebarSegment = light ? Gdiplus::Color(0xffE3E3E8u) : Gdiplus::Color(255, 42, 42, 48);
    SidebarActiveSeg = light ? Gdiplus::Color(0xffFFFFFFu) : Gdiplus::Color(255, 58, 58, 66);
}

    // macOS Traffic Lights
    inline Gdiplus::Color TrafficClose(255, 255, 95, 86);     // #ff5f56
    inline Gdiplus::Color TrafficMin(255, 255, 189, 46);      // #ffbd2e
    inline Gdiplus::Color TrafficMax(255, 39, 201, 63);       // #27c93f
}

// Draw a smooth rounded rectangle
inline void fillRoundedRect(Gdiplus::Graphics& g, const Gdiplus::Brush& brush, const Gdiplus::RectF& rect, float radius) {
    if (rect.Width <= 0 || rect.Height <= 0) return;
    float d = radius * 2.0f;
    if (d > rect.Width) d = rect.Width;
    if (d > rect.Height) d = rect.Height;

    Gdiplus::GraphicsPath path;
    path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
    g.FillPath(&brush, &path);
}

inline void drawRoundedRect(Gdiplus::Graphics& g, const Gdiplus::Pen& pen, const Gdiplus::RectF& rect, float radius) {
    if (rect.Width <= 0 || rect.Height <= 0) return;
    float d = radius * 2.0f;
    if (d > rect.Width) d = rect.Width;
    if (d > rect.Height) d = rect.Height;

    Gdiplus::GraphicsPath path;
    path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
    g.DrawPath(&pen, &path);
}

} // namespace safari
