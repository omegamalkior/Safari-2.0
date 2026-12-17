#pragma once

#include <windows.h>
#include <unknwn.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <unordered_set>
#include <unordered_map>
#include <future>
#include "visit_merge.h"
#include "shortcuts.h"
#include <memory>
#include "webkit_host.h"
#include "downloads.h"
#include "settings_page.h"

namespace safari {

enum class SidebarTab {
    Bookmarks,
    ReadingList,
    History
};

struct Tab {
    std::unique_ptr<WebView> webView;
    std::wstring title = L"Start Page";
    std::wstring url = L"chronos:start";
    bool isLoading = false;
};

struct BookmarkItem {
    std::wstring title;
    std::wstring url;
    std::wstring domain;
    COLORREF color;
    wchar_t letter;
};

struct ReadingItem {
    std::wstring title;
    std::wstring url;
    std::wstring domain;
    std::wstring excerpt;
};

class Browser {
public:
    Browser();
    ~Browser();

    bool initialize(HWND hwnd);
    void handleResize();
    void paint(HDC hdc);

    // Mouse & Keyboard interaction
    void onMouseMove(POINT pt);
    void cancelWindowPress() { m_pressedLight = 0; }
    bool fullScreen() const { return m_fullScreen; }
    void onMouseDown(POINT pt);
    void onSecondaryClick(POINT pt,bool middle);
    bool scrollSidebar(POINT pt,int delta);
    size_t m_skip=0;
    void onMouseUp(POINT pt);
    void onMouseLeave();
    bool onKeyDown(WPARAM key);

    void navigate(const std::wstring& input);
    void createTab(const std::wstring& url = L"chronos:start",WKPageConfigurationRef supplied=nullptr);
    void closeTab(size_t index);
    void selectTab(size_t index);

    void toggleSidebar();
    void toggleDownloadsPopover();
    bool isDownloadsPopoverOpen() const { return m_downloadsPopoverOpen; }

    bool isHitInteractive(POINT pt) const;
    bool onSetCursor();
    void onProgressTimer();
    void pollDrive();
    static constexpr UINT driveReady = WM_APP + 37;
    void collectDrive();
    void pollReading();
    void pollPhone();
    void refreshAppearance();
    void searchChanged(HWND input);
    bool matches(const std::wstring& title,const std::wstring& url) const {
        if (m_sidebarSearchQuery.empty()) return true;
        auto contains=[&](const std::wstring& text) {
            return FindNLSStringEx(LOCALE_NAME_INVARIANT,FIND_FROMSTART|NORM_IGNORECASE,
                text.c_str(),-1,m_sidebarSearchQuery.c_str(),-1,nullptr,nullptr,nullptr,0)>=0;
        };
        return contains(title) || contains(url);
    }
    HWND window() const { return m_hwnd; }
    HWND activeWebViewHwnd() const;

private:
    HWND m_hwnd = nullptr;
    HWND m_editAddress = nullptr;
    HWND m_editSidebarSearch = nullptr;
    WNDPROC m_origEditProc = nullptr;
    WNDPROC m_origSearchProc = nullptr;

    UINT m_dpi = 96;
    bool m_sidebarOpen = false;
    bool m_downloadsPopoverOpen = false;
    SidebarTab m_activeSidebarTab = SidebarTab::Bookmarks;
    std::wstring m_sidebarSearchQuery;
    std::wstring m_hoveredLink;
    void setHoveredLink(std::wstring key);

    // Tabs
    std::vector<Tab> m_tabs;
    size_t m_activeTab = 0;

    // Data lists
    std::vector<BookmarkItem> m_bookmarks;
    std::vector<ReadingItem> m_readingList;
    std::vector<HistoryItem> m_history;
    RecentVisits<std::wstring> m_visited;
    std::wstring m_resultQuery;
    std::vector<HistoryItem> m_results;
    void indexVisit(const std::wstring& url,long long stamp);
    bool completeAddress(HWND edit) const;
    std::vector<HistoryItem>& historyRows();
    unsigned favoriteMarks() const;
    void updateStartPages();
    drive::Config m_drive = drive::Config::load();
    std::shared_ptr<drive::Reader> m_reader = std::make_shared<drive::Reader>();
    std::future<drive::Batch> m_poll;
    std::future<void> m_driveWorker;
    drive::Rows m_pending;
    drive::Config m_readingShare;
    drive::Rows m_readingPending;
    std::future<bool> m_readingJob;
    size_t m_readingInFlight=0;
    void configureReading(bool shortcut=false);
    drive::Config m_phone;
    shortcuts::Snapshot m_snapshot;
    std::future<shortcuts::Snapshot> m_phoneJob;
    void configurePhone();
    void finishReading();
    bool m_restoring=false;
    long long m_cleared = 0;
    bool m_unavailable = false;
    void mergeDrive(drive::Batch batch);

    // Hit test regions
    RECT m_btnTrafficClose{};
    RECT m_btnTrafficMin{};
    RECT m_btnTrafficMax{};
    RECT m_btnSidebarToggle{};
    RECT m_btnNavBack{};
    RECT m_btnNavForward{};
    RECT m_addressBarRect{};
    RECT m_btnFormat{};
    RECT m_btnReload{};
    RECT m_btnDownloads{};
    RECT m_btnShare{};
    RECT m_btnNewTabToolbar{};
    RECT m_btnOverview{};

    RECT m_tabBarRect{};
    std::vector<RECT> m_tabRects;
    std::vector<RECT> m_tabCloseRects;
    RECT m_btnNewTabInBar{};

    RECT m_sidebarRect{};
    RECT m_segBookmarksRect{};
    RECT m_segReadingRect{};
    RECT m_segHistoryRect{};
    RECT m_sidebarSearchRect{};
    RECT m_btnClearHistoryRect{};
    RECT m_btnSettings{};
    std::vector<RECT> m_sidebarItemRects;

    RECT m_downloadsPopoverRect{};
    RECT m_btnClearDownloadsRect{};
    RECT m_btnOpenFolderRect{};
    std::vector<RECT> m_downloadItemRects;
    std::vector<RECT> m_downloadRevealRects;

    // Hover states
    int lightAt(POINT pt) const;
    void toggleFullScreen();
    int m_pressedLight = 0;
    bool m_fullScreen = false;
    LONG_PTR m_normalStyle = 0;
    WINDOWPLACEMENT m_normalPlacement{ sizeof(WINDOWPLACEMENT) };
    int m_hoverTraffic = 0; // 1=close, 2=min, 3=max
    bool m_hoverSidebar = false;
    bool m_hoverSettings = false;
    bool m_hoverBack = false;
    bool m_hoverForward = false;
    bool m_hoverAddress = false;
    bool m_hoverFormat = false;
    bool m_hoverReload = false;
    bool m_hoverDownloads = false;
    bool m_hoverShare = false;
    bool m_hoverNewTab = false;
    bool m_hoverOverview = false;
    int m_hoverTab = -1;
    int m_hoverTabClose = -1;
    bool m_hoverNewTabInBar = false;

    // Browser settings & preferences
    BrowserSettings m_settings;
    std::wstring getDefaultTabUrl() const;

    // Sidebar state
    int m_sidebarWidth = 250;
    bool m_isDraggingSidebar = false;
    POINT m_lastMousePos{};
    RECT m_sidebarSplitterRect{};

    void updateLayout();
    void initData();
    void openFind();
    void saveLibrary();
    void configureExchange(bool disable);
    std::string startPage() const;
    void saveCurrent(bool reading);
    void showSection(SidebarTab section);
    bool m_finding=false;
    bool m_canSave=true;
    std::vector<std::wstring> m_closed;
    std::wstring m_findText;
    void recordHistory(const std::wstring& title, const std::wstring& url);
    void handleInternalUrl(size_t tabIdx, const std::wstring& target);
    int findTabIndex(const WebView* view) const;

    void paintTopChrome(Gdiplus::Graphics& g, int width);
    void paintTabBar(Gdiplus::Graphics& g);
    void paintSidebar(Gdiplus::Graphics& g, int height);

    HWND m_hwndDownloadsPopup = nullptr;
    void paintDownloadsPopup(HDC hdc);
    void onDownloadsPopupClick(POINT pt);

    static LRESULT CALLBACK editSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK searchSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK downloadsPopupProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
};

} // namespace safari
