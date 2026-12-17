#include "browser.h"
#include "library.h"
#include "retry.h"
#include "apple_history.h"
#include <shobjidl.h>
#include "history_exchange.h"
#include <WebKit/WKContext.h>
#include <WebKit/WKString.h>
#include <map>
#include "gfx.h"
#include "util.h"
#include "start_page.h"
#include "settings_page.h"
#include "downloads_page.h"
#include <gdiplus.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdio>

#pragma comment(lib, "shell32.lib")

namespace safari {

Browser::Browser() = default;

Browser::~Browser() {
    DownloadsManager::instance().setChangeListener({});
    if (m_editAddress && IsWindow(m_editAddress)) {
        SetWindowLongPtrW(m_editAddress,GWLP_WNDPROC,(LONG_PTR)m_origEditProc);
        SetWindowLongPtrW(m_editAddress,GWLP_USERDATA,0);
        DestroyWindow(m_editAddress);
        m_editAddress=nullptr;
    }
    if (m_editSidebarSearch && IsWindow(m_editSidebarSearch)) {
        SetWindowLongPtrW(m_editSidebarSearch,GWLP_WNDPROC,(LONG_PTR)m_origSearchProc);
        DestroyWindow(m_editSidebarSearch);
    }
    KillTimer(m_hwnd,2003);
    KillTimer(m_hwnd,2005);
    KillTimer(m_hwnd,2004);
    finishReading();
    if (m_poll.valid()) {
        try {
            auto batch=m_poll.get();
            m_pending.insert(m_pending.end(),batch.unsent.begin(),batch.unsent.end());
        } catch (...) {}
    }
    if (!m_pending.empty()) {
        try { m_pending=m_reader->poll(m_drive,m_pending).unsent; } catch (...) {}
    }
    drive::storeRetries(m_drive,m_pending);
    if (m_hwndDownloadsPopup && IsWindow(m_hwndDownloadsPopup)) {
        DestroyWindow(m_hwndDownloadsPopup);
        m_hwndDownloadsPopup = nullptr;
    }
    for (auto& tab : m_tabs) {
        if (tab.webView) {
            tab.webView->destroy();
        }
    }
    m_tabs.clear();
    WebKitHost::instance().shutdown();
}

std::string Browser::startPage() const {
    prefs::Library::List favorites;
    std::unordered_set<std::wstring> marks;
    for(auto& b:m_bookmarks) {
        favorites.emplace_back(b.title,b.url);
        auto key=visitedKey(b.url);
        if(m_visited.contains(key)) marks.insert(std::move(key));
    }
    return getStartPageHtml(favorites,m_drive.root.empty()?"History exchange is off":
        m_unavailable?"History exchange needs attention":m_drive.writer.empty()?"History exchange: receive only":"History exchange: sending and receiving",marks,m_phone.root.empty()?nullptr:&m_snapshot);
}

static std::filesystem::path choosePrivateFolder(HWND m_hwnd,const wchar_t* title) {
    std::filesystem::path folder;
    IFileOpenDialog* picker=nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker)))) return {};
    picker->SetOptions(FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT);
    picker->SetTitle(title);
    IShellItem* result=nullptr;
    if (SUCCEEDED(picker->Show(m_hwnd)) && SUCCEEDED(picker->GetResult(&result))) {
        PWSTR value=nullptr;
        if(SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH,&value))){
            folder=value;
            CoTaskMemFree(value);
        }
        result->Release();
    }
    picker->Release();
    return folder;
}

void Browser::pollPhone() {
    if (m_phone.root.empty())return;
    try {
        if(m_phoneJob.valid()){
            if (m_phoneJob.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
            auto next=m_phoneJob.get();
            if(next!=m_snapshot){m_snapshot=std::move(next);updateStartPages();}
        }
        m_phoneJob=std::async(std::launch::async,[dir=m_phone.root]{return shortcuts::read(dir);});
    } catch (...) {m_snapshot.issue=true;}
}

void Browser::configurePhone() {
    if(!drive::env(L"SAFARI2_SILENT_TEST").empty())return;
    drive::Config next;
    if(m_phone.root.empty()){
        next.root=choosePrivateFolder(m_hwnd,L"Select the private folder containing your Shortcuts link files");
        if(next.root.empty())return;
    }
    if (!next.save(shortcuts::settings())) {
        MessageBoxW(m_hwnd,L"Could not save the folder preference.",L"Links from Shortcuts",MB_OK);
        return;
    }
    KillTimer(m_hwnd,2005);
    if(m_phoneJob.valid()){try{(void)m_phoneJob.get();}catch(...){}}
    m_phone=std::move(next);
    m_snapshot={};
    if(!m_phone.root.empty()){SetTimer(m_hwnd,2005,5000,nullptr);pollPhone();}
    updateStartPages();
}

void Browser::configureReading(bool shortcut) {
    if (!drive::env(L"SAFARI2_DRIVE_DIR").empty() || !drive::env(L"SAFARI2_SILENT_TEST").empty()) return;
    drive::Config next;
    if (m_readingShare.writer.empty()) {
        if (MessageBoxW(m_hwnd,shortcut?
            L"Save each future Ctrl+Shift+D URL as a readable text file for Apple Shortcuts? Choose a private, empty Outbox folder. Ordinary visits are excluded.":
            L"Share future Reading List saves with the iPhone companion?\n\n"
            L"Ctrl+Shift+D will write the full URL to a readable file. Ordinary visits are excluded. "
            L"Choose the companion's private Visits folder and enable Reading List on one Apple device.",
            L"Safari Reading List",MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
        next.root=choosePrivateFolder(m_hwnd,shortcut?L"Select your private Shortcuts Outbox":L"Choose the companion's private Visits folder");
        if (next.root.empty()) return;
        GUID id{}; wchar_t value[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,value,40)) return;
        next.writer=(shortcut?L"shortcut-":L"")+std::wstring(value+1,36);
    } else if (MessageBoxW(m_hwnd,L"Stop sharing and discard unsent saves? Existing shared files and Safari items remain.",
                             L"Safari Reading List",MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
    if (!next.save(drive::Config::readingSettings())) {
        MessageBoxW(m_hwnd,L"Could not save Reading List preferences.",L"Safari Reading List",MB_OK);
        return;
    }
    KillTimer(m_hwnd,2004);
    finishReading();
    drive::forgetRetries(m_readingShare);
    m_readingPending.clear();
    m_readingShare=std::move(next);
}

void Browser::finishReading() {
    if (!m_readingJob.valid()) return;
    try {
        if (m_readingJob.get()) {
            m_readingPending.erase(m_readingPending.begin(),m_readingPending.begin()+m_readingInFlight);
            drive::storeRetries(m_readingShare,m_readingPending,true);
        }
    } catch (...) { /* Keep the original queue for the next attempt. */ }
    m_readingInFlight=0;
}

void Browser::pollReading() {
    if (m_readingJob.valid() && m_readingJob.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    finishReading();
    if (m_readingPending.empty()) {KillTimer(m_hwnd,2004);return;}
    SetTimer(m_hwnd,2004,5000,nullptr);
    m_readingInFlight=m_readingPending.size();
    try {
        m_readingJob=std::async(std::launch::async,[cfg=m_readingShare,rows=m_readingPending]() mutable {
            if(cfg.writer.starts_with(L"shortcut-"))return shortcuts::publish(cfg,rows);
            return !drive::Reader{}.poll(cfg,std::move(rows),true).unavailable;
        });
    } catch (...) {m_readingInFlight=0;}
}

void Browser::configureExchange(bool disable) {
    if (!drive::env(L"SAFARI2_DRIVE_DIR").empty()) {
        MessageBoxW(m_hwnd,L"The launch environment controls history exchange. Remove SAFARI2_DRIVE_DIR for in-app setup.",L"History Exchange",MB_OK);
        return;
    }
    drive::Config chosen;
    if (!disable) {
        chosen.root=choosePrivateFolder(m_hwnd,L"Choose the private Visits folder in iCloud Drive");
        if(chosen.root.empty())return;
        int pick=MessageBoxW(m_hwnd,
            L"Send new Windows visits to this folder?\n\nYes writes full URLs, including searches and private links, to readable files. There is no private browsing exclusion. Unsent visits are kept locally after a normal exit and retried on launch. Use only an unshared folder.\n\nNo receives visits only. Cancel leaves the current setting unchanged.\n\nThis exchanges files, not native Safari history.",
            L"History Exchange",MB_YESNOCANCEL|MB_DEFBUTTON2|MB_ICONINFORMATION);
        if(pick!=IDYES && pick!=IDNO)return;
        if(pick==IDYES) {
            if(chosen.root==m_drive.root && !m_drive.writer.empty()) chosen.writer=m_drive.writer;
            else {
                GUID id{};wchar_t label[40]{};
                if(FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,label,40))return;
                chosen.writer=std::wstring(label+1,36);
            }
        }
    }
    if (chosen.root==m_drive.root && chosen.writer==m_drive.writer) return;
    if(!chosen.save(drive::Config::settingsFile())) {
        MessageBoxW(m_hwnd,L"Could not save the selected folder.",L"History Exchange",MB_OK);
        return;
    }
    KillTimer(m_hwnd,2003);
    if(m_poll.valid()) {try{(void)m_poll.get();}catch(...){}}
    m_pending.clear();
    m_restoring=false;
    m_reader=std::make_shared<drive::Reader>();
    drive::forgetRetries(m_drive);
    m_drive=std::move(chosen);
    m_unavailable=false;
    if(!m_drive.root.empty()){
        SetTimer(m_hwnd,2003,3000,nullptr);
        pollDrive();
    }
    refreshAppearance();
}

unsigned Browser::favoriteMarks() const {
    unsigned marks=0;
    for(size_t i=0;i<24 && i<m_bookmarks.size();++i)
        if(m_visited.contains(visitedKey(m_bookmarks[i].url)))marks|=1u<<i;
    return marks;
}

void Browser::updateStartPages() {
    std::string html;
    for(auto& tab:m_tabs) {
        if (!tab.webView || tab.url!=L"chronos:start")continue;
        if (html.empty())html=startPage();
        tab.webView->loadHtml(html,"chronos:start");
    }
}

void Browser::saveLibrary() {
    updateStartPages();
    if (!m_canSave) return;
    prefs::Library data;
    data.mode=appearance;
    data.options=m_settings;
    for (const auto& b:m_bookmarks) data.bookmarks.emplace_back(b.title,b.url);
    for (const auto& b:m_readingList) data.reading.emplace_back(b.title,b.url);
    if (!data.save(prefs::location()))
        SetWindowTextW(m_hwnd,L"Safari 2.0 | Changes could not be saved");
}

void Browser::showSection(SidebarTab section) {
    m_activeSidebarTab=section;
    m_sidebarSearchQuery.clear();m_skip=0;
    if (m_editSidebarSearch) SetWindowTextW(m_editSidebarSearch,L"");
    if (!m_sidebarOpen) toggleSidebar();
    InvalidateRect(m_hwnd,nullptr,FALSE);
}

void Browser::saveCurrent(bool reading) {
    if (m_activeTab>=m_tabs.size()) return;
    auto& tab=m_tabs[m_activeTab];
    if (!exchange::web(toUtf8(tab.url))) return;
    auto name=tab.title.empty()?extractDomain(tab.url):tab.title;
    if (reading) {
        if (!m_readingShare.writer.empty()) {
            if (m_readingPending.size()<512) {
                m_readingPending.emplace_back(drive::now(),toUtf8(tab.url));
                drive::storeRetries(m_readingShare,m_readingPending,true);
                pollReading();
            } else SetWindowTextW(m_hwnd,L"Safari 2.0 | Reading List sharing queue full");
        }
        std::erase_if(m_readingList,[&](auto& b){return b.url==tab.url;});
        m_readingList.insert(m_readingList.begin(),ReadingItem{name,tab.url,extractDomain(tab.url),tab.url});
    } else {
        std::erase_if(m_bookmarks,[&](auto& b){return b.url==tab.url;});
        m_bookmarks.insert(m_bookmarks.begin(),BookmarkItem{name,tab.url,extractDomain(tab.url),RGB(0,122,255),wchar_t(towupper(name[0]))});
    }
    saveLibrary();
    showSection(reading?SidebarTab::ReadingList:SidebarTab::Bookmarks);
}

void Browser::initData() {
    prefs::Library data;
    auto path=prefs::location();
    if (data.load(path)) {
        m_settings=data.options;
        appearance=data.mode;
        applyAppearance();
        for(auto& [name,url]:data.bookmarks)
            m_bookmarks.push_back({name,url,extractDomain(url),RGB(0,122,255),name.empty()?L'B':wchar_t(towupper(name[0]))});
        for(auto& [name,url]:data.reading)
            m_readingList.push_back({name,url,extractDomain(url),url});
        return;
    }
    std::error_code ec;
    m_canSave=!path.empty() && !std::filesystem::exists(path,ec) && !ec;
    m_bookmarks.push_back({ L"Apple", L"https://www.apple.com", L"apple.com", RGB(51, 153, 255), L'A' });
    m_bookmarks.push_back({ L"Google", L"https://www.google.com", L"google.com", RGB(234, 67, 53), L'G' });
    m_bookmarks.push_back({ L"YouTube", L"https://www.youtube.com", L"youtube.com", RGB(255, 0, 0), L'Y' });
    m_bookmarks.push_back({ L"GitHub", L"https://github.com", L"github.com", RGB(110, 84, 148), L'G' });
    m_bookmarks.push_back({ L"Wikipedia", L"https://www.wikipedia.org", L"wikipedia.org", RGB(99, 110, 114), L'W' });
    m_bookmarks.push_back({ L"Reddit", L"https://www.reddit.com", L"reddit.com", RGB(255, 69, 0), L'R' });
    m_bookmarks.push_back({ L"LinkedIn", L"https://www.linkedin.com", L"linkedin.com", RGB(0, 119, 181), L'L' });
    m_bookmarks.push_back({ L"Netflix", L"https://www.netflix.com", L"netflix.com", RGB(229, 9, 20), L'N' });

    m_readingList.push_back({ L"WebKit \u2014 Open Source Web Browser Engine", L"https://webkit.org", L"webkit.org", L"WebKit powers Apple Safari and provides fast, standards-compliant web rendering." });
    m_readingList.push_back({ L"Apple Human Interface Guidelines", L"https://developer.apple.com/design/human-interface-guidelines", L"developer.apple.com", L"Explore guidelines for creating smooth, fluid, high quality user interfaces." });
}

bool Browser::initialize(HWND hwnd) {
    m_hwnd = hwnd;
    m_dpi = GetDpiForWindow(hwnd);
    initData();

    // Hook downloads listener
    DownloadsManager::instance().setChangeListener([this]() {
        updateLayout();
        if (m_hwnd) InvalidateRect(m_hwnd, nullptr, FALSE);
        if (m_hwndDownloadsPopup && IsWindowVisible(m_hwndDownloadsPopup)) {
            InvalidateRect(m_hwndDownloadsPopup, nullptr, FALSE);
        }
        static ULONGLONG s_lastDlPageUpdate = 0;
        ULONGLONG now = GetTickCount64();
        if (now - s_lastDlPageUpdate >= 300) {
            s_lastDlPageUpdate = now;
            for (size_t i = 0; i < m_tabs.size(); ++i) {
                if (m_tabs[i].url == L"chronos:downloads" || m_tabs[i].url == L"safari:downloads") {
                    if (m_tabs[i].webView) {
                        m_tabs[i].webView->loadHtml(getDownloadsPageHtml(), "chronos:downloads");
                    }
                }
            }
        }
    });

    // Register and create floating downloads popup window
    WNDCLASSEXW pc = { sizeof(WNDCLASSEXW) };
    pc.lpfnWndProc = downloadsPopupProc;
    pc.hInstance = GetModuleHandle(nullptr);
    pc.lpszClassName = L"ChronosDownloadsPopupClass";
    pc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    pc.hbrBackground = (HBRUSH)GetStockObject(NULL_BRUSH);
    pc.style = CS_DROPSHADOW | CS_HREDRAW | CS_VREDRAW;
    RegisterClassExW(&pc);

    m_hwndDownloadsPopup = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        pc.lpszClassName,
        L"",
        WS_POPUP | WS_CLIPSIBLINGS,
        0, 0, 384, 340,
        m_hwnd, nullptr, GetModuleHandle(nullptr), this);

    // Create Address Bar Edit Control (hidden initially, shown on click)
    m_editAddress = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | ES_AUTOHSCROLL | ES_LEFT,
        0, 0, 0, 0,
        m_hwnd, (HMENU)1001, GetModuleHandle(nullptr), nullptr);

    SetWindowLongPtrW(m_editAddress, GWLP_USERDATA, (LONG_PTR)this);
    m_origEditProc = (WNDPROC)SetWindowLongPtrW(m_editAddress, GWLP_WNDPROC, (LONG_PTR)editSubclassProc);

    HFONT hFont = CreateFontW(
        -MulDiv(11, m_dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Variable Text");
    SendMessageW(m_editAddress, WM_SETFONT, (WPARAM)hFont, TRUE);

    // Initial Tab with Chronos Start Page or command-line URL
    m_editSidebarSearch=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL,
        36,92,150,20,hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (m_editSidebarSearch) {
        SetWindowLongPtrW(m_editSidebarSearch,GWLP_USERDATA,(LONG_PTR)this);
        m_origSearchProc=(WNDPROC)SetWindowLongPtrW(m_editSidebarSearch,GWLP_WNDPROC,(LONG_PTR)searchSubclassProc);
        SendMessageW(m_editSidebarSearch,WM_SETFONT,(WPARAM)hFont,FALSE);
        SendMessageW(m_editSidebarSearch,EM_SETLIMITTEXT,256,0);
    }
    int nArgs = 0;
    LPWSTR* szArgList = CommandLineToArgvW(GetCommandLineW(), &nArgs);
    std::wstring initialUrl = L"chronos:start";
    if (szArgList && nArgs > 1) {
        initialUrl = normalizeInput(szArgList[1]);
    }
    if (szArgList) LocalFree(szArgList);
    // Combine the two feeds for the 200 most recent sidebar entries.
    std::map<std::string,long long> latest;
    exchange::read([&](long long stamp,const std::string& url) {
        auto& previous=latest[webVisitKey(url)];
        if (stamp>previous) previous=stamp;
    });
    std::vector<std::pair<long long,std::string>> ordered;
    for (auto& [url,time] : latest) ordered.emplace_back(time,url);
    std::sort(ordered.rbegin(),ordered.rend());
    for (auto& [time,url] : ordered) {
        indexVisit(toUtf16(url),time);
        if (m_history.size()>=200) continue;
        HistoryItem item{};
        item.stamp=time;
        item.url=toUtf16(url);
        item.domain=extractDomain(item.url);
        item.title=item.domain;
        ULARGE_INTEGER ticks{};
        ticks.QuadPart=116444736000000000ULL + time*10ULL;
        FILETIME utc{ticks.LowPart,ticks.HighPart},local{};
        if (FileTimeToLocalFileTime(&utc,&local) && FileTimeToSystemTime(&local,&item.time))
            m_history.push_back(item);
    }
    if (drive::env(L"SAFARI2_DRIVE_DIR").empty()) {
        m_phone=drive::Config::readSaved(shortcuts::settings());
        if(!m_phone.root.empty()){SetTimer(m_hwnd,2005,5000,nullptr);pollPhone();}
        m_readingShare=drive::Config::readSaved(drive::Config::readingSettings());
        m_readingPending=drive::restoreRetries(m_readingShare);
        if (!m_readingPending.empty()) pollReading();
    }
    m_pending=drive::restoreRetries(m_drive);
    m_restoring=!m_pending.empty();
    createTab(initialUrl);
    if (m_tabs.empty()) return false;
    if (!m_drive.root.empty()) {
        SetTimer(m_hwnd,2003,3000,nullptr);
        pollDrive();
    }
    handleResize();
    return true;
}

int Browser::findTabIndex(const WebView* view) const {
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        if (m_tabs[i].webView.get() == view) return (int)i;
    }
    return -1;
}

std::wstring Browser::getDefaultTabUrl() const {
    if (m_settings.newTabSetting == L"Homepage") {
        return m_settings.homepage.empty() ? L"chronos:start" : m_settings.homepage;
    }
    if (m_settings.newTabSetting == L"Empty Page") {
        return L"about:blank";
    }
    return L"chronos:start";
}

void Browser::createTab(const std::wstring& url,WKPageConfigurationRef supplied) {
    auto tab = Tab{};
    tab.url = url;
    if (url == L"chronos:settings" || url == L"safari:settings") {
        tab.title = L"Settings";
    } else if (url == L"chronos:downloads" || url == L"safari:downloads") {
        tab.title = L"Downloads";
    } else if (url == L"chronos:start" || url == L"safari:start") {
        tab.title = L"Start Page";
    } else {
        tab.title = L"Loading\u2026";
    }
    tab.webView = std::make_unique<WebView>();

    RECT webBounds{ 0, 86, 1200, 800 };
    if (!tab.webView->create(m_hwnd, webBounds,supplied)) return;
    if (m_settings.pageZoom != 1.0) {
        tab.webView->setPageZoom(m_settings.pageZoom);
    }

    size_t newIndex = m_tabs.size();
    auto* viewPtr = tab.webView.get();

    viewPtr->onMediaFullscreen=[this,viewPtr](bool enable){
        if(findTabIndex(viewPtr)!=static_cast<int>(m_activeTab))return;
        if(enable!=m_fullScreen)toggleFullScreen();
        handleResize();
    };
    viewPtr->onTitleChanged = [this, viewPtr](const std::wstring& newTitle) {
        int idx = findTabIndex(viewPtr);
        if (idx >= 0 && (size_t)idx < m_tabs.size()) {
            m_tabs[idx].title = newTitle.empty() ? extractDomain(m_tabs[idx].url) : newTitle;
            if (m_activeTab == (size_t)idx) {
                SetWindowTextW(m_hwnd, (m_tabs[idx].title + L" \u2014 Safari 2.0").c_str());
            }
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
    };

    viewPtr->onUrlChanged = [this, viewPtr](const std::wstring& newUrl) {
        int idx = findTabIndex(viewPtr);
        if (idx >= 0 && (size_t)idx < m_tabs.size()) {
            if (m_tabs[idx].url == newUrl && newUrl.find(L'?') == std::wstring::npos) {
                return;
            }
            if (newUrl.starts_with(L"chronos:") || newUrl.starts_with(L"safari:")) {
                if (newUrl.find(L"?") != std::wstring::npos ||
                    newUrl == L"chronos:clear" || newUrl == L"safari:clear" ||
                    m_tabs[idx].url != newUrl) {
                    handleInternalUrl((size_t)idx, newUrl);
                }
                return;
            }
            m_tabs[idx].url = newUrl;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
    };

    viewPtr->onVisitFinished = [this, viewPtr](const std::wstring& completed) {
        int idx=findTabIndex(viewPtr);
        if (idx>=0 && isWebUrl(completed) && exchange::web(toUtf8(completed))) {
            recordHistory(m_tabs[idx].title,completed);
            InvalidateRect(m_hwnd,nullptr,FALSE);
        }
    };

    viewPtr->onLinkHovered = [this,viewPtr](const std::wstring& url) {
        if (drive::env(L"SAFARI2_SILENT_TEST")==L"1")
            SetPropW(m_hwnd,L"S2TestHoverCalls",reinterpret_cast<HANDLE>(
                reinterpret_cast<size_t>(GetPropW(m_hwnd,L"S2TestHoverCalls"))+(url.empty()?1:1001)));
        // Hidden test desktops report an immediate pointer leave.
        if (url.empty() && drive::env(L"SAFARI2_TEST_HOVER_HOLD")==L"1" && drive::env(L"SAFARI2_SILENT_TEST")==L"1") return;
        if (findTabIndex(viewPtr)!=static_cast<int>(m_activeTab)) return;
        setHoveredLink(isWebUrl(url) ? visitedKey(url) : std::wstring{});
    };
    viewPtr->onLoadingChanged = [this, viewPtr](bool loading) {
        int idx = findTabIndex(viewPtr);
        if (idx >= 0 && (size_t)idx < m_tabs.size()) {
            m_tabs[idx].isLoading = loading;
            if (m_activeTab == (size_t)idx) {
                if (loading) {
                    setHoveredLink({});
                    SetTimer(m_hwnd, 2002, 60, nullptr);
                } else {
                    KillTimer(m_hwnd, 2002);
                }
                InvalidateRect(m_hwnd, &m_addressBarRect, FALSE);
            }
        }
    };

    viewPtr->onNewPage=[this](WKPageConfigurationRef cfg)->WKPageRef{
        auto count=m_tabs.size();
        createTab(L"about:blank",cfg);
        return m_tabs.size()==count+1?m_tabs.back().webView->page():nullptr;
    };
    m_tabs.push_back(std::move(tab));
    selectTab(newIndex);
    if(supplied) return;
    if (url == L"chronos:start" || url == L"safari:start") {
        viewPtr->loadHtml(startPage(), "chronos:start");
    } else if (url == L"chronos:settings" || url == L"safari:settings") {
        viewPtr->loadHtml(getSettingsPageHtml(m_settings), "chronos:settings");
    } else if (url == L"chronos:downloads" || url == L"safari:downloads") {
        viewPtr->loadHtml(getDownloadsPageHtml(), "chronos:downloads");
    } else {
        viewPtr->loadUrl(url);
    }

}

void Browser::selectTab(size_t index) {
    if (index >= m_tabs.size()) return;
    setHoveredLink({});

    if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].webView) {
        m_tabs[m_activeTab].webView->setVisible(false);
    }

    m_finding=false;
    ShowWindow(m_editAddress,SW_HIDE);
    m_activeTab = index;

    handleResize();

    if (m_tabs[m_activeTab].webView) {
        m_tabs[m_activeTab].webView->setVisible(true);
        m_tabs[m_activeTab].webView->setFocus();
    }

    if (m_tabs[m_activeTab].isLoading) {
        SetTimer(m_hwnd, 2002, 60, nullptr);
    } else {
        KillTimer(m_hwnd, 2002);
    }

    SetWindowTextW(m_hwnd, (m_tabs[m_activeTab].title + L" \u2014 Safari 2.0").c_str());
    RedrawWindow(m_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
}

HWND Browser::activeWebViewHwnd() const {
    if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].webView) {
        return m_tabs[m_activeTab].webView->window();
    }
    return nullptr;
}

void Browser::closeTab(size_t index) {
    if (index >= m_tabs.size()) return;

    if (m_tabs.size() == 1) {
        PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        return;
    }

    const auto& closed=m_tabs[index].url;
    if (isWebUrl(closed)) {
        if(m_closed.size()>=25) m_closed.erase(m_closed.begin());
        m_closed.push_back(closed);
    }
    if(index<m_activeTab) --m_activeTab;
    if (m_tabs[index].webView) {
        m_tabs[index].webView->destroy();
    }

    m_tabs.erase(m_tabs.begin() + index);

    if (m_activeTab >= m_tabs.size()) {
        m_activeTab = m_tabs.size() - 1;
    }
    selectTab(m_activeTab);
}

void Browser::handleInternalUrl(size_t tabIdx, const std::wstring& target) {
    if (tabIdx >= m_tabs.size() || !m_tabs[tabIdx].webView) return;

    if (target.starts_with(L"chronos:reveal?id=") || target.starts_with(L"safari:reveal?id=")) {
        size_t eq = target.find(L'=');
        if (eq != std::wstring::npos) {
            uint64_t id = _wcstoui64(target.c_str() + eq + 1, nullptr, 10);
            for (const auto& item : DownloadsManager::instance().items()) {
                if (item.id == id) {
                    revealFileInExplorer(item.filePath);
                    break;
                }
            }
        }
        m_tabs[tabIdx].title = L"Downloads";
        m_tabs[tabIdx].url = L"chronos:downloads";
        m_tabs[tabIdx].webView->loadHtml(getDownloadsPageHtml(), "chronos:downloads");
        return;
    }
    if (target.starts_with(L"chronos:reveal_folder") || target.starts_with(L"safari:reveal_folder")) {
        revealFileInExplorer(L"");
        m_tabs[tabIdx].title = L"Downloads";
        m_tabs[tabIdx].url = L"chronos:downloads";
        m_tabs[tabIdx].webView->loadHtml(getDownloadsPageHtml(), "chronos:downloads");
        return;
    }
    if (target.starts_with(L"chronos:cancel?id=") || target.starts_with(L"safari:cancel?id=")) {
        size_t eq = target.find(L'=');
        if (eq != std::wstring::npos) {
            uint64_t id = _wcstoui64(target.c_str() + eq + 1, nullptr, 10);
            WebView::cancelDownload(id);
        }
        m_tabs[tabIdx].title = L"Downloads";
        m_tabs[tabIdx].url = L"chronos:downloads";
        m_tabs[tabIdx].webView->loadHtml(getDownloadsPageHtml(), "chronos:downloads");
        return;
    }
    if (target.starts_with(L"chronos:remove?id=") || target.starts_with(L"safari:remove?id=")) {
        size_t eq = target.find(L'=');
        if (eq != std::wstring::npos) {
            uint64_t id = _wcstoui64(target.c_str() + eq + 1, nullptr, 10);
            DownloadsManager::instance().removeDownload(id);
        }
        m_tabs[tabIdx].title = L"Downloads";
        m_tabs[tabIdx].url = L"chronos:downloads";
        m_tabs[tabIdx].webView->loadHtml(getDownloadsPageHtml(), "chronos:downloads");
        return;
    }
    if (target == L"chronos:clear" || target == L"safari:clear") {
        DownloadsManager::instance().clearCompleted();
        m_tabs[tabIdx].title = L"Downloads";
        m_tabs[tabIdx].url = L"chronos:downloads";
        m_tabs[tabIdx].webView->loadHtml(getDownloadsPageHtml(), "chronos:downloads");
        return;
    }
    if (target.starts_with(L"chronos:setting?") || target.starts_with(L"safari:setting?")) {
        size_t qPos = target.find(L'?');
        std::wstring query = target.substr(qPos + 1);
        size_t hashPos = query.find(L'#');
        std::wstring hashPart = (hashPos != std::wstring::npos) ? query.substr(hashPos) : L"";
        if (hashPos != std::wstring::npos) query = query.substr(0, hashPos);

        std::wstring key, val;
        size_t kPos = query.find(L"key=");
        size_t vPos = query.find(L"&val=");
        if (kPos != std::wstring::npos && vPos != std::wstring::npos) {
            key = query.substr(kPos + 4, vPos - (kPos + 4));
            val = decodeSetting(query.substr(vPos + 5));
        }

        if (key==L"appearance" && (val==L"Light" || val==L"Dark" || val==L"System")) {
            appearance=val;
            refreshAppearance();
        } else if (key == L"showFullUrl") {
            m_settings.showFullUrl = (val == L"true");
            InvalidateRect(m_hwnd, &m_addressBarRect, FALSE);
        } else if (key == L"searchEngine") {
            m_settings.searchEngine = val;
        } else if (key == L"newTab") {
            m_settings.newTabSetting = val;
        } else if (key == L"homepage") {
            if (val==L"chronos:start" || exchange::web(toUtf8(val))) m_settings.homepage=val;
        } else if (key==L"zoomPercent") {
            double factor=wcstod(val.c_str(),nullptr)/100.;
            if(factor>=0.5 && factor<=3) {
                m_settings.pageZoom=factor;
                for(auto& tab:m_tabs) if(tab.webView) tab.webView->setPageZoom(factor);
            }
        }
        saveLibrary();
        std::string baseUrl = "chronos:settings" + toUtf8(hashPart);
        m_tabs[tabIdx].webView->loadHtml(getSettingsPageHtml(m_settings), baseUrl);
        return;
    }
    if (target == L"chronos:open_downloads_folder" || target == L"safari:open_downloads_folder") {
        revealFileInExplorer(getDownloadsFolder());
        return;
    }
    if (target == L"chronos:clear_all_data" || target == L"safari:clear_all_data") {
        m_history.clear(); m_visited.clear(); m_results.clear(); m_resultQuery.clear(); updateStartPages(); m_skip=0; m_closed.clear(); m_cleared=drive::now();
        if (auto ctx=WebKitHost::instance().context()) WKContextClearVisitedLinks(ctx);
        DownloadsManager::instance().clearCompleted();
        m_tabs[tabIdx].webView->loadHtml(getSettingsPageHtml(m_settings), "chronos:settings#privacy");
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (target == L"chronos:start" || target == L"safari:start") {
        if (m_tabs[tabIdx].url == target && m_tabs[tabIdx].title == L"Start Page") return;
        m_tabs[tabIdx].title = L"Start Page";
        m_tabs[tabIdx].url = target;
        m_tabs[tabIdx].webView->loadHtml(startPage(), "chronos:start");
        return;
    }
    if (target == L"chronos:settings" || target == L"safari:settings" || target.starts_with(L"chronos:settings#")) {
        if (m_tabs[tabIdx].url == target && m_tabs[tabIdx].title == L"Settings") return;
        m_tabs[tabIdx].title = L"Settings";
        m_tabs[tabIdx].url = target;
        m_tabs[tabIdx].webView->loadHtml(getSettingsPageHtml(m_settings), "chronos:settings");
        return;
    }
    if (target == L"chronos:downloads" || target == L"safari:downloads") {
        if (m_tabs[tabIdx].url == target && m_tabs[tabIdx].title == L"Downloads") return;
        m_tabs[tabIdx].title = L"Downloads";
        m_tabs[tabIdx].url = target;
        m_tabs[tabIdx].webView->loadHtml(getDownloadsPageHtml(), "chronos:downloads");
        return;
    }
}

void Browser::navigate(const std::wstring& input) {
    std::wstring target = normalizeInput(input, m_settings.searchEngine);
    if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].webView) {
        if (target.starts_with(L"chronos:") || target.starts_with(L"safari:")) {
            handleInternalUrl(m_activeTab, target);
        } else {
            m_tabs[m_activeTab].url = target;
            m_tabs[m_activeTab].webView->loadUrl(target);
        }
    }
    ShowWindow(m_editAddress, SW_HIDE);
    if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].webView) {
        m_tabs[m_activeTab].webView->setFocus();
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Browser::recordHistory(const std::wstring& title, const std::wstring& url) {
    auto utf8=toUtf8(url);
    exchange::record(utf8);
    auto key=visitedKey(url);
    auto previous=favoriteMarks();
    indexVisit(key,drive::now());
    if (previous!=favoriteMarks()) updateStartPages();
    if (auto ctx=WebKitHost::instance().context()) {
        if (auto link=WKStringCreateWithUTF8CString(utf8.c_str())) {
            WKContextAddVisitedLink(ctx,link);
            WKRelease(link);
        }
    }
    HistoryItem item{};
    item.stamp=drive::now();
    if (!m_drive.writer.empty() && exchange::web(utf8)) {
        if (m_pending.size()<512) m_pending.emplace_back(item.stamp,utf8);
        else m_unavailable=true;
    }
    item.title = title.empty() ? extractDomain(url) : title;
    item.url = key;
    item.domain = extractDomain(url);
    GetLocalTime(&item.time);

    std::erase_if(m_history,[&](const HistoryItem& prior){ return prior.url==key; });
    m_history.insert(m_history.begin(), item);
    if (m_history.size() > 200) m_history.pop_back();
}

void Browser::refreshAppearance() {
    applyAppearance();
    refreshWindowIcons(m_hwnd);
    InvalidateRect(m_hwnd,nullptr,FALSE);
    if (m_hwndDownloadsPopup) InvalidateRect(m_hwndDownloadsPopup,nullptr,FALSE);
    for (auto& tab : m_tabs) {
        if (!tab.webView) continue;
        if (tab.url==L"chronos:start") tab.webView->loadHtml(startPage(),"chronos:start");
        if (tab.url==L"chronos:downloads") tab.webView->loadHtml(getDownloadsPageHtml(),"chronos:downloads");
    }
}

void Browser::collectDrive() {
    // A queued message from a previous configuration may still be in flight.
    // Never wait on a new provider operation on the window thread.
    if (!m_poll.valid() || m_poll.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    try { mergeDrive(m_poll.get()); }
    catch (...) { m_unavailable=true; }
}

void Browser::pollDrive() {
    if (m_drive.root.empty()) return;
    collectDrive();
    if (m_poll.valid()) return;
    try {
        auto reader=m_reader;
        std::packaged_task<drive::Batch()> read([reader,config=m_drive,pending=m_pending]() mutable {
            return reader->poll(config,std::move(pending));
        });
        auto result=read.get_future();
        // Notify only after the result is ready. The periodic poll remains a
        // fallback if the notification is lost, and owns the polling cadence.
        m_driveWorker=std::async(std::launch::async,[window=m_hwnd,read=std::move(read)]() mutable {
            read();
            PostMessageW(window,Browser::driveReady,0,0);
        });
        m_poll=std::move(result);
        m_pending.clear();
    } catch (...) { m_unavailable=true; }
}

void Browser::mergeDrive(drive::Batch batch) {
    if (m_restoring && batch.unsent.empty()) {
        drive::forgetRetries(m_drive);
        m_restoring=false;
    }
    const bool before=m_unavailable;
    m_unavailable=batch.unavailable;
    for (auto& row: batch.unsent) if (m_pending.size()<512) m_pending.push_back(std::move(row));
    auto ctx=WebKitHost::instance().context();
    auto previous=batch.visits.empty()?0u:favoriteMarks();
    const auto shown=mergeVisits(m_history,batch.visits,m_cleared,[this,ctx](const std::string& url,long long stamp) {
        indexVisit(toUtf16(url),stamp);
        if (ctx) {
            if (auto link=WKStringCreateWithUTF8CString(url.c_str())) {
                WKContextAddVisitedLink(ctx,link);
                WKRelease(link);
            }
        }
    });
    if (drive::env(L"SAFARI2_SILENT_TEST")==L"1")
        SetPropW(m_hwnd,L"S2TestHistory",reinterpret_cast<HANDLE>(m_history.size()));
    if (before!=m_unavailable || (!batch.visits.empty() && previous!=favoriteMarks())) updateStartPages();
    if (shown || before!=m_unavailable || (!batch.visits.empty() && !m_sidebarSearchQuery.empty())) InvalidateRect(m_hwnd,nullptr,FALSE);
}

void Browser::toggleSidebar() {
    m_sidebarOpen = !m_sidebarOpen;
    handleResize();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Browser::toggleDownloadsPopover() {
    m_downloadsPopoverOpen = !m_downloadsPopoverOpen;
    if (m_hwndDownloadsPopup) {
        if (m_downloadsPopoverOpen) {
            int itemCount = (int)DownloadsManager::instance().items().size();
            int popHeight = (itemCount == 0) ? 120 : std::clamp(52 + itemCount * 54 + 38, 144, 340);
            int popWidth = 384;

            POINT pt{ m_btnDownloads.left - (popWidth - 48), 50 };
            ClientToScreen(m_hwnd, &pt);
            SetWindowPos(m_hwndDownloadsPopup, HWND_TOPMOST, pt.x, pt.y, popWidth, popHeight, SWP_SHOWWINDOW);
            SetFocus(m_hwndDownloadsPopup);
            InvalidateRect(m_hwndDownloadsPopup, nullptr, TRUE);
        } else {
            ShowWindow(m_hwndDownloadsPopup, SW_HIDE);
        }
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Browser::handleResize() {
    if (!m_hwnd) return;

    RECT client{};
    GetClientRect(m_hwnd, &client);
    int width = client.right - client.left;
    int height = client.bottom - client.top;

    if (width>0) m_sidebarWidth=std::min(m_sidebarWidth,std::max(228,width-470));
    int sidebarWidth = m_sidebarOpen ? m_sidebarWidth : 0;
    if (m_editSidebarSearch) {
        if (!m_sidebarOpen) ShowWindow(m_editSidebarSearch,SW_HIDE);
        else SetWindowPos(m_editSidebarSearch,HWND_TOP,36,92,m_sidebarWidth-62,20,SWP_NOACTIVATE);
    }
    int topChromeHeight = m_fullScreen ? 0 : (m_tabs.size()>1 ? 86 : 50);
    if(m_fullScreen)sidebarWidth=0;

    RECT webRect{
        sidebarWidth,
        topChromeHeight,
        width,
        height
    };

    if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].webView) {
        m_tabs[m_activeTab].webView->setBounds(webRect);
    }

    updateLayout();
}

void Browser::updateLayout() {
    RECT client{};
    GetClientRect(m_hwnd, &client);
    int width = client.right - client.left;
    int height = client.bottom - client.top;

    // Traffic lights
    m_btnTrafficClose = RECT{ 14, 18, 26, 30 };
    m_btnTrafficMin   = RECT{ 32, 18, 44, 30 };
    m_btnTrafficMax   = RECT{ 50, 18, 62, 30 };

    const int left=m_sidebarOpen ? m_sidebarWidth : 0;
    const int toggle=m_sidebarOpen ? left-46 : 78;
    m_btnSidebarToggle={toggle,9,toggle+34,41};
    const int nav=m_sidebarOpen ? left+10 : 134;
    m_btnNavBack={nav,9,nav+32,41};
    m_btnNavForward={nav+32,9,nav+64,41};
    const int available=width-left;
    int addrWidth=std::max(90,std::min(available/2,width-168-nav-78));
    int addrLeft=std::max(nav+76,left+(available-addrWidth)/2);
    addrLeft=std::min(addrLeft,width-158-addrWidth);
    m_addressBarRect = RECT{ addrLeft, 9, addrLeft + addrWidth, 43 };
    m_btnFormat = RECT{ m_addressBarRect.left + 4, 11, m_addressBarRect.left + 32, 39 };
    m_btnReload = RECT{ m_addressBarRect.right - 32, 11, m_addressBarRect.right - 4, 39 };

    // Right Action Buttons
    bool hasAnyDownloads = !DownloadsManager::instance().items().empty();
    if (hasAnyDownloads) {
        m_btnDownloads      = RECT{ width - 146, 10, width - 114, 42 };
    } else {
        m_btnDownloads      = RECT{ 0, 0, 0, 0 };
    }
    m_btnShare          = RECT{ width - 110, 10, width - 78, 42 };
    m_btnNewTabToolbar  = RECT{ width - 74, 10, width - 42, 42 };
    m_btnOverview       = RECT{ width - 38, 10, width - 6, 42 };

    // Tab Bar
    m_tabBarRect = RECT{ 12, 52, width - 12, 84 };
    m_tabRects.clear();
    m_tabCloseRects.clear();

    size_t count = m_tabs.size();
    m_btnNewTabInBar={};
    if (count > 1) {
        int availWidth = width - left - 60;
        int maxTabW = 240;
        int minTabW = 120;
        const size_t visible=std::min(count,size_t(std::max(1,availWidth/(minTabW+4))));
        const size_t first=std::min(count-visible,m_activeTab>visible/2?m_activeTab-visible/2:0);
        int tabW=std::clamp((availWidth-int(visible-1)*4)/int(visible),minTabW,maxTabW);
        int curX = left+12;

        for (size_t i = 0; i < count; ++i) {
            if(i<first || i>=first+visible){m_tabRects.push_back({});m_tabCloseRects.push_back({});continue;}
            RECT tr{ curX, 52, curX + tabW, 83 };
            m_tabRects.push_back(tr);
            RECT cr{ tr.right - 22, 59, tr.right - 6, 75 };
            m_tabCloseRects.push_back(cr);
            curX += tabW + 4;
        }

        m_btnNewTabInBar = RECT{ curX + 2, 53, curX + 30, 81 };
    }

    // Sidebar Rectangles
    if (m_sidebarOpen) {
        int sbW = m_sidebarWidth;
        m_sidebarRect = RECT{ 0, 0, sbW, height };
        m_sidebarSplitterRect = RECT{ sbW - 4, 0, sbW + 4, height };

        m_segBookmarksRect={10,50,40,80};
        m_segReadingRect={40,50,sbW-40,80};
        m_segHistoryRect={sbW-40,50,sbW-10,80};
        m_sidebarSearchRect={12,88,sbW-12,116};
        m_btnClearHistoryRect={sbW-130,120,sbW-10,146};
        m_btnSettings = RECT{ 12, height - 44, sbW - 12, height - 10 };
    } else {
        m_sidebarRect = {};
        m_sidebarSplitterRect = {};
    }

    // Downloads Popover
    m_downloadsPopoverRect = RECT{ m_btnDownloads.left - 240, 50, m_btnDownloads.left + 80, 360 };
    m_btnClearDownloadsRect = RECT{ m_downloadsPopoverRect.right - 60, 58, m_downloadsPopoverRect.right - 14, 78 };
    m_btnOpenFolderRect = RECT{ m_downloadsPopoverRect.left + 14, 324, m_downloadsPopoverRect.right - 14, 350 };
}

void Browser::paint(HDC hdc) {
    RECT client{};
    GetClientRect(m_hwnd, &client);
    int width = client.right - client.left;
    int height = client.bottom - client.top;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, width, height);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    Gdiplus::Graphics g(memDC);
    g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    // Fill background
    Gdiplus::SolidBrush bgBrush(colors::WindowBg);
    g.FillRectangle(&bgBrush, 0, 0, width, height);

    paintTopChrome(g, width);
    if (m_tabs.size()>1) paintTabBar(g);

    if (m_sidebarOpen) {
        paintSidebar(g, height);
    }

    BitBlt(hdc, 0, 0, width, height, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void Browser::paintTopChrome(Gdiplus::Graphics& g, int width) {
    // Top Chrome Background
    Gdiplus::SolidBrush chromeBrush(colors::ChromeBg);
    int barH=m_tabs.size()>1?86:50;
    g.FillRectangle(&chromeBrush,0,0,width,barH);
    if (m_sidebarOpen) {
        Gdiplus::SolidBrush edge(colors::SidebarBg);
        g.FillRectangle(&edge,0,0,m_sidebarWidth,50);
    }
    Gdiplus::Pen borderPen(colors::ChromeBorder,1.0f);
    g.DrawLine(&borderPen,0,barH-1,width,barH-1);
    auto capsule=[&](int x,int w){
        Gdiplus::RectF box(float(x),9.f,float(w),32.f);
        Gdiplus::LinearGradientBrush shine(box,
            colors::light?Gdiplus::Color(250,255,255,255):Gdiplus::Color(238,71,71,76),
            colors::light?Gdiplus::Color(230,243,243,245):Gdiplus::Color(238,50,50,55),90.f);
        fillRoundedRect(g,shine,box,16);
        Gdiplus::Pen rim(colors::light?Gdiplus::Color(30,0,0,0):Gdiplus::Color(38,255,255,255),1.f);
        drawRoundedRect(g,rim,box,16);
    };
    capsule(m_btnSidebarToggle.left-5,44);
    capsule(m_btnNavBack.left,64);
    capsule(width-114,106);
    const bool active = GetActiveWindow() == m_hwnd || m_hoverTraffic;
    auto light = [&](RECT r, Gdiplus::Color color, int id) {
        const int x = int(r.left)+6, y = int(r.top)+6;
        Gdiplus::SolidBrush fill(active ? color : Gdiplus::Color(255,118,118,123));
        g.FillEllipse(&fill, x-6, y-6, 12, 12);
        Gdiplus::Pen edge(Gdiplus::Color(55,0,0,0), 0.8f);
        g.DrawEllipse(&edge,x-6,y-6,12,12);
        if (!m_hoverTraffic) return;
        if (m_pressedLight == id && m_hoverTraffic == id) {
            Gdiplus::SolidBrush shade(Gdiplus::Color(60,0,0,0));
            g.FillEllipse(&shade,x-6,y-6,12,12);
        }
        Gdiplus::Pen glyph(Gdiplus::Color(188,16,16,16),1.3f);
        if (id == 1) {
            g.DrawLine(&glyph,x-3,y-3,x+3,y+3);
            g.DrawLine(&glyph,x+3,y-3,x-3,y+3);
        } else if (id == 2 || (GetKeyState(VK_MENU)&0x8000)) {
            g.DrawLine(&glyph,x-3,y,x+3,y);
            if (id==3) g.DrawLine(&glyph,x,y-3,x,y+3);
        } else {
            Gdiplus::SolidBrush ink(Gdiplus::Color(180,0,32,0));
            for (int d : {-1,1}) {
                int a = m_fullScreen ? 1 : 3, b = m_fullScreen ? -5 : 1;
                Gdiplus::Point tri[] = {{x+d*a,y+d*a},{x-d*b,y+d*a},{x+d*a,y-d*b}};
                g.FillPolygon(&ink,tri,3);
            }
        }
    };
    light(m_btnTrafficClose,colors::TrafficClose,1);
    light(m_btnTrafficMin,colors::TrafficMin,2);
    light(m_btnTrafficMax,colors::TrafficMax,3);

    // Sidebar Toggle Icon
    if (m_hoverSidebar) {
        Gdiplus::SolidBrush hoverBg(colors::ChromeBorder);
        fillRoundedRect(g, hoverBg, Gdiplus::RectF((float)m_btnSidebarToggle.left, (float)m_btnSidebarToggle.top, 32.0f, 32.0f), 6.0f);
    }
    Gdiplus::Pen iconPen(m_hoverSidebar ? colors::TextPrimary : colors::TextSecondary, 1.5f);
    g.DrawRectangle(&iconPen, (int)m_btnSidebarToggle.left + 7, (int)m_btnSidebarToggle.top + 9, 18, 14);
    g.DrawLine(&iconPen, (int)m_btnSidebarToggle.left + 13, (int)m_btnSidebarToggle.top + 9, (int)m_btnSidebarToggle.left + 13, (int)m_btnSidebarToggle.top + 23);

    int nav=m_btnNavBack.left;
    Gdiplus::Pen back(colors::TextPrimary,1.55f),forward(colors::TextSecondary,1.55f);
    Gdiplus::Point a[]={{nav+18,19},{nav+12,25},{nav+18,31}};
    Gdiplus::Point b[]={{nav+45,19},{nav+51,25},{nav+45,31}};
    g.DrawLines(&back,a,3); g.DrawLines(&forward,b,3);
    g.DrawLine(&borderPen,nav+32,18,nav+32,32);

    // Smart Search Field (Address Bar)
    Gdiplus::RectF addrRectF(
        (float)m_addressBarRect.left, (float)m_addressBarRect.top,
        (float)(m_addressBarRect.right - m_addressBarRect.left),
        (float)(m_addressBarRect.bottom - m_addressBarRect.top));

    capsule(m_addressBarRect.left,m_addressBarRect.right-m_addressBarRect.left);
    Gdiplus::Pen lines(colors::TextSecondary,1.15f);
    int x=m_addressBarRect.left+14;
    for(int i=0;i<3;++i) g.DrawLine(&lines,x,21+i*4,x+12-i*2,21+i*4);
    // Domain or Full URL Text
    std::wstring displayHost;
    if (m_activeTab < m_tabs.size()) {
        if (m_settings.showFullUrl) {
            displayHost = m_tabs[m_activeTab].url;
        } else {
            displayHost = extractDomain(m_tabs[m_activeTab].url);
        }
    } else {
        displayHost = L"Start Page";
    }
    Gdiplus::Font fontDomain(L"Segoe UI Variable Text", 10.0f, Gdiplus::FontStyleRegular);
    Gdiplus::SolidBrush textPrimary(colors::TextPrimary);

    Gdiplus::StringFormat format;
    format.SetAlignment(Gdiplus::StringAlignmentCenter);
    format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    Gdiplus::RectF textBoundF(
        (float)m_btnFormat.right + 18.0f,
        addrRectF.Y,
        (float)(m_btnReload.left - (m_btnFormat.right + 18.0f)),
        addrRectF.Height
    );
    g.DrawString(displayHost.c_str(), -1, &fontDomain, textBoundF, &format, &textPrimary);

    // Keep history in browser chrome. Never alter the page, its styles or
    // the displayed origin to show whether the hovered target was visited.
    if (!m_hoveredLink.empty() && m_visited.contains(m_hoveredLink)) {
        const int left=m_addressBarRect.right+5;
        const int right=(m_btnDownloads.right ? m_btnDownloads.left : m_btnShare.left)-5;
        auto ink=colors::light ? Gdiplus::Color(255,103,58,183) : Gdiplus::Color(255,206,176,255);
        if (right-left>=14) {
            Gdiplus::Pen pen(ink,1.6f);
            g.DrawEllipse(&pen,left+1,19,12,12);
            Gdiplus::Point check[]={{left+4,25},{left+6,27},{left+10,23}};
            g.DrawLines(&pen,check,3);
        }
        if (right-left>=98) {
            Gdiplus::Font label(L"Segoe UI",12.0f,Gdiplus::FontStyleRegular,Gdiplus::UnitPixel);
            Gdiplus::SolidBrush brush(ink);
            g.DrawString(L"Visited link",-1,&label,Gdiplus::RectF(float(left+16),9,76,32),&format,&brush);
        }
    }

    // Reload Icon
    Gdiplus::Pen reloadPen(m_hoverReload ? colors::TextPrimary : colors::TextSecondary, 1.6f);
    g.DrawArc(&reloadPen, (float)m_btnReload.left + 6.0f, (float)m_btnReload.top + 6.0f, 13.0f, 13.0f, 45.0f, 270.0f);

    // Loading Progress Bar
    if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].isLoading && m_tabs[m_activeTab].webView) {
        double prog = m_tabs[m_activeTab].webView->estimatedProgress();
        if (prog < 0.08) prog = 0.08;
        if (prog < 0.98) {
            int barWidth = (int)((addrRectF.Width - 16.0f) * (float)prog);
            Gdiplus::SolidBrush progBrush(colors::AccentBlue);
            g.FillRectangle(&progBrush, (int)addrRectF.X + 8, (int)addrRectF.Y + (int)addrRectF.Height - 3, barWidth, 2);
        }
    }

    // Right Action Buttons
    bool hasAnyDownloads = !DownloadsManager::instance().items().empty();
    if (hasAnyDownloads) {
        float dlCenterX = (float)m_btnDownloads.left + 16.0f;
        float dlCenterY = (float)m_btnDownloads.top + 16.0f;
        float dlRadius = 9.0f;

        bool hasActive = DownloadsManager::instance().hasActiveDownloads();
        double overallProg = DownloadsManager::instance().overallProgress();

        if (m_hoverDownloads) {
            Gdiplus::SolidBrush hoverBg(colors::ChromeBorder);
            fillRoundedRect(g, hoverBg, Gdiplus::RectF((float)m_btnDownloads.left, (float)m_btnDownloads.top, 32.0f, 32.0f), 6.0f);
        }

        if (hasActive) {
            // Track ring
            Gdiplus::Pen trackPen(Gdiplus::Color(255, 65, 65, 75), 2.0f);
            g.DrawEllipse(&trackPen, dlCenterX - dlRadius, dlCenterY - dlRadius, dlRadius * 2.0f, dlRadius * 2.0f);

            // Progress sweep ring (starts from 12 o'clock / -90 deg, sweeps clockwise)
            float sweepAngle = std::max(20.0f, (float)(overallProg * 360.0));
            Gdiplus::Pen progressPen(colors::AccentBlue, 2.2f);
            g.DrawArc(&progressPen, dlCenterX - dlRadius, dlCenterY - dlRadius, dlRadius * 2.0f, dlRadius * 2.0f, -90.0f, sweepAngle);

            // Downward Arrow in center
            Gdiplus::Pen arrowPen(colors::AccentBlue, 1.6f);
            g.DrawLine(&arrowPen, dlCenterX, dlCenterY - 4.0f, dlCenterX, dlCenterY + 4.0f);
            Gdiplus::PointF arrowHead[3] = {
                { dlCenterX - 3.5f, dlCenterY + 1.0f },
                { dlCenterX, dlCenterY + 4.5f },
                { dlCenterX + 3.5f, dlCenterY + 1.0f }
            };
            g.DrawLines(&arrowPen, arrowHead, 3);
        } else {
            Gdiplus::Pen dlPen(m_hoverDownloads ? colors::TextPrimary : colors::TextSecondary, 1.6f);
            g.DrawEllipse(&dlPen, dlCenterX - dlRadius, dlCenterY - dlRadius, dlRadius * 2.0f, dlRadius * 2.0f);
            g.DrawLine(&dlPen, dlCenterX, dlCenterY - 5.0f, dlCenterX, dlCenterY + 3.0f);
            Gdiplus::PointF arrowHead[3] = {
                { dlCenterX - 4.0f, dlCenterY },
                { dlCenterX, dlCenterY + 4.0f },
                { dlCenterX + 4.0f, dlCenterY }
            };
            g.DrawLines(&dlPen, arrowHead, 3);
        }
    }

    // Share Button (Safari open square box with upward arrow)
    if (m_hoverShare) {
        Gdiplus::SolidBrush hoverBg(colors::ChromeBorder);
        fillRoundedRect(g, hoverBg, Gdiplus::RectF((float)m_btnShare.left, (float)m_btnShare.top, 32.0f, 32.0f), 6.0f);
    }
    Gdiplus::Pen sharePen(m_hoverShare ? colors::TextPrimary : colors::TextSecondary, 1.6f);
    float shX = (float)m_btnShare.left + 16.0f;
    float shY = (float)m_btnShare.top + 16.0f;
    Gdiplus::PointF boxPts[4] = {
        { shX - 7.0f, shY - 1.0f },
        { shX - 7.0f, shY + 7.0f },
        { shX + 7.0f, shY + 7.0f },
        { shX + 7.0f, shY - 1.0f }
    };
    g.DrawLines(&sharePen, boxPts, 4);
    g.DrawLine(&sharePen, shX, shY + 3.0f, shX, shY - 8.0f);
    Gdiplus::PointF arrPts[3] = {
        { shX - 3.5f, shY - 4.5f },
        { shX, shY - 8.5f },
        { shX + 3.5f, shY - 4.5f }
    };
    g.DrawLines(&sharePen, arrPts, 3);

    // New Tab Toolbar (+)
    if (m_hoverNewTab) {
        Gdiplus::SolidBrush hoverBg(colors::ChromeBorder);
        fillRoundedRect(g, hoverBg, Gdiplus::RectF((float)m_btnNewTabToolbar.left, (float)m_btnNewTabToolbar.top, 32.0f, 32.0f), 6.0f);
    }
    Gdiplus::Pen newTabPen(m_hoverNewTab ? colors::TextPrimary : colors::TextSecondary, 1.6f);
    float ntX = (float)m_btnNewTabToolbar.left + 16.0f;
    float ntY = (float)m_btnNewTabToolbar.top + 16.0f;
    g.DrawLine(&newTabPen, ntX, ntY - 6.0f, ntX, ntY + 6.0f);
    g.DrawLine(&newTabPen, ntX - 6.0f, ntY, ntX + 6.0f, ntY);

    // Overview Button (Show All Tabs - Safari Two Overlapping Cards)
    if (m_hoverOverview) {
        Gdiplus::SolidBrush hoverBg(colors::ChromeBorder);
        fillRoundedRect(g, hoverBg, Gdiplus::RectF((float)m_btnOverview.left, (float)m_btnOverview.top, 32.0f, 32.0f), 6.0f);
    }
    Gdiplus::Pen ovPen(m_hoverOverview ? colors::TextPrimary : colors::TextSecondary, 1.4f);
    Gdiplus::SolidBrush ovBg(m_hoverOverview ? colors::ChromeBorder : colors::ChromeBg);
    fillRoundedRect(g, ovBg, Gdiplus::RectF((float)m_btnOverview.left + 7.0f, (float)m_btnOverview.top + 9.0f, 12.0f, 10.0f), 2.0f);
    drawRoundedRect(g, ovPen, Gdiplus::RectF((float)m_btnOverview.left + 7.0f, (float)m_btnOverview.top + 9.0f, 12.0f, 10.0f), 2.0f);
    fillRoundedRect(g, ovBg, Gdiplus::RectF((float)m_btnOverview.left + 12.0f, (float)m_btnOverview.top + 13.0f, 12.0f, 10.0f), 2.0f);
    drawRoundedRect(g, ovPen, Gdiplus::RectF((float)m_btnOverview.left + 12.0f, (float)m_btnOverview.top + 13.0f, 12.0f, 10.0f), 2.0f);
}

void Browser::paintTabBar(Gdiplus::Graphics& g) {
    if (m_tabs.size()<2) return;
    Gdiplus::Font tabFont(L"Segoe UI Variable Text", 9.5f, Gdiplus::FontStyleRegular);
    Gdiplus::SolidBrush textPrim(colors::TextPrimary);
    Gdiplus::SolidBrush textMuted(colors::TextSecondary);

    for (size_t i = 0; i < m_tabRects.size(); ++i) {
        const RECT& tr = m_tabRects[i];
        if(IsRectEmpty(&tr))continue;
        bool isActive = (i == m_activeTab);
        bool isHover = (m_hoverTab == (int)i);

        Gdiplus::RectF rf((float)tr.left, (float)tr.top, (float)(tr.right - tr.left), (float)(tr.bottom - tr.top));

        if (isActive) {
            Gdiplus::SolidBrush activeBrush(colors::TabActive);
            fillRoundedRect(g, activeBrush, rf, 7.0f);
            Gdiplus::Pen border(colors::TabBorder, 1.0f);
            drawRoundedRect(g, border, rf, 7.0f);
        } else if (isHover) {
            Gdiplus::SolidBrush hoverBrush(colors::TabHover);
            fillRoundedRect(g, hoverBrush, rf, 7.0f);
        } else {
            // Divider on right of inactive tab
            Gdiplus::Pen divPen(colors::ChromeBorder, 1.0f);
            g.DrawLine(&divPen, (int)tr.right + 2, (int)tr.top + 6, (int)tr.right + 2, (int)tr.bottom - 6);
        }

        // Letter Favicon squircle
        wchar_t letter = m_tabs[i].title.empty() ? L'S' : towupper(m_tabs[i].title[0]);
        wchar_t lbuf[2] = { letter, 0 };

        Gdiplus::SolidBrush badgeBrush(isActive ? colors::AccentBlue : Gdiplus::Color(255, 75, 75, 82));
        fillRoundedRect(g, badgeBrush, Gdiplus::RectF(rf.X + 8.0f, rf.Y + 7.0f, 16.0f, 16.0f), 4.0f);

        Gdiplus::Font fontL(L"Segoe UI Variable Text", 8.0f, Gdiplus::FontStyleBold);
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::SolidBrush letterInk(Gdiplus::Color(255,255,255,255));
        g.DrawString(lbuf, -1, &fontL, Gdiplus::RectF(rf.X + 8.0f, rf.Y + 7.0f, 16.0f, 16.0f), &sf, &letterInk);

        // Title text
        Gdiplus::StringFormat tf;
        tf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        tf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        tf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::RectF textRf(rf.X + 28.0f, rf.Y, rf.Width - 48.0f, rf.Height);
        g.DrawString(m_tabs[i].title.c_str(), -1, &tabFont, textRf, &tf, isActive ? &textPrim : &textMuted);

        // Center the strokes on the actual tab-close target.
        const auto& button=m_tabCloseRects[i];
        const float cx=(button.left+button.right)*0.5f;
        const float cy=(button.top+button.bottom)*0.5f;
        const bool over=m_hoverTabClose==static_cast<int>(i);
        if(over){
            Gdiplus::SolidBrush highlight(colors::light ? Gdiplus::Color(35,0,0,0)
                                                       : Gdiplus::Color(48,255,255,255));
            g.FillEllipse(&highlight,cx-8.f,cy-8.f,16.f,16.f);
        }
        Gdiplus::Pen cross(over ? colors::TextPrimary : colors::TextSecondary,1.45f);
        cross.SetStartCap(Gdiplus::LineCapRound);
        cross.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&cross,cx-3.5f,cy-3.5f,cx+3.5f,cy+3.5f);
        g.DrawLine(&cross,cx+3.5f,cy-3.5f,cx-3.5f,cy+3.5f);
    }

    // Plus (+) button in tab bar
    if (m_tabs.size() > 0) {
        Gdiplus::Pen plusPen(colors::TextSecondary, 1.6f);
        g.DrawLine(&plusPen, (int)m_btnNewTabInBar.left + 14, (int)m_btnNewTabInBar.top + 8, (int)m_btnNewTabInBar.left + 14, (int)m_btnNewTabInBar.top + 20);
        g.DrawLine(&plusPen, (int)m_btnNewTabInBar.left + 8, (int)m_btnNewTabInBar.top + 14, (int)m_btnNewTabInBar.left + 20, (int)m_btnNewTabInBar.top + 14);
    }
}

void Browser::paintSidebar(Gdiplus::Graphics& g, int height) {
    int sbW = m_sidebarWidth;
    Gdiplus::SolidBrush sideBg(colors::SidebarBg);
    g.FillRectangle(&sideBg, 0, 50, sbW, height - 50);

    Gdiplus::Pen border(colors::SidebarBorder, 1.0f);
    g.DrawLine(&border, sbW - 1, 0, sbW - 1, (int)height);

    // Splitter border highlight
    Gdiplus::Pen splitPen(Gdiplus::Color(45, 255, 255, 255), 1.0f);
    g.DrawLine(&splitPen, sbW - 2, 0, sbW - 2, (int)height);

    Gdiplus::Font heading(L"Segoe UI",10.5f,Gdiplus::FontStyleBold);
    Gdiplus::SolidBrush visitedInk(colors::light?Gdiplus::Color(255,103,58,183):Gdiplus::Color(255,206,176,255));
    Gdiplus::SolidBrush textWhite(colors::TextPrimary),textMuted(colors::TextSecondary),button(colors::SidebarSegment);
    Gdiplus::StringFormat sfCenter;
    sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    const wchar_t* title=m_activeSidebarTab==SidebarTab::History?(m_unavailable?L"History !":L"History"):
        m_activeSidebarTab==SidebarTab::ReadingList?L"Reading List":L"Bookmarks";
    g.DrawString(title,-1,&heading,Gdiplus::PointF(46.f,55.f),&textWhite);
    g.FillEllipse(&button,11,51,27,27); g.FillEllipse(&button,sbW-38,51,27,27);
    Gdiplus::Pen glyph(colors::TextSecondary,1.5f);
    g.DrawLine(&glyph,26,59,21,64); g.DrawLine(&glyph,21,64,26,69);
    for(int i=0;i<3;i++) g.FillEllipse(&textMuted,sbW-32+i*6,63,3,3);

    // Search Box (28px height, modern rounded)
    Gdiplus::SolidBrush searchBg(colors::SidebarSegment);
    fillRoundedRect(g, searchBg, Gdiplus::RectF(12.0f, 88.0f, (float)(sbW - 24), 28.0f), 14.0f);

    Gdiplus::Font searchFont(L"Segoe UI Variable Text", 9.5f, Gdiplus::FontStyleRegular);
    Gdiplus::SolidBrush phBrush(colors::TextMuted);
    Gdiplus::Pen glassPen(colors::TextMuted, 1.3f);
    g.DrawEllipse(&glassPen, 22.0f, 96.0f, 7.0f, 7.0f);
    g.DrawLine(&glassPen, 27.0f, 101.0f, 31.0f, 105.0f);

    const wchar_t* searchPh = (m_activeSidebarTab == SidebarTab::Bookmarks) ? L"Search Bookmarks" :
                              (m_activeSidebarTab == SidebarTab::ReadingList) ? L"Search Reading List" : L"Search History";
    g.DrawString(m_sidebarSearchQuery.empty()?searchPh:m_sidebarSearchQuery.c_str(), -1, &searchFont, Gdiplus::PointF(36.0f, 93.0f), &phBrush);

    // Section Header Tag & Items List
    Gdiplus::Font sectionHeaderFont(L"Segoe UI Variable Text", 8.5f, Gdiplus::FontStyleBold);
    Gdiplus::SolidBrush headerTagBrush(colors::TextSecondary);
    Gdiplus::Font itemFont(L"Segoe UI Variable Text", 10.0f, Gdiplus::FontStyleRegular);
    Gdiplus::Font itemBoldFont(L"Segoe UI Variable Text", 10.0f, Gdiplus::FontStyleBold);
    Gdiplus::Font subFont(L"Segoe UI Variable Text", 8.5f, Gdiplus::FontStyleRegular);

    if (m_activeSidebarTab == SidebarTab::History) {
        g.DrawString(L"RECENT", -1, &sectionHeaderFont, Gdiplus::PointF(14.0f, 126.0f), &headerTagBrush);

        Gdiplus::Font clearFont(L"Segoe UI Variable Text", 8.5f, Gdiplus::FontStyleRegular);
        Gdiplus::SolidBrush blueBrush(colors::AccentBlue);
        Gdiplus::StringFormat sfFar;
        sfFar.SetAlignment(Gdiplus::StringAlignmentFar);
        g.DrawString((exchange::folder().empty() && m_drive.root.empty()) ? L"Clear History\x2026" : L"Clear Session Only", -1, &clearFont, Gdiplus::RectF(14.0f, 126.0f, (float)(sbW - 28), 18.0f), &sfFar, &blueBrush);

        int curY = 150;
        size_t skip=m_skip;
        for (const auto& h : historyRows()) {
            if (!matches(h.title,h.url)) continue;
            if (skip) {--skip;continue;}
            if (curY > height - 60) break;

            Gdiplus::SolidBrush circleBg(colors::ChromeBorder);
            fillRoundedRect(g, circleBg, Gdiplus::RectF(14.0f, (float)curY + 2.0f, 20.0f, 20.0f), 5.0f);

            wchar_t lbuf[2] = { (wchar_t)::towupper(h.domain.empty() ? L'H' : h.domain[0]), 0 };
            Gdiplus::Font lf(L"Segoe UI Variable Text", 8.5f, Gdiplus::FontStyleBold);
            Gdiplus::StringFormat sfCenterBadge;
            sfCenterBadge.SetAlignment(Gdiplus::StringAlignmentCenter);
            sfCenterBadge.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            g.DrawString(lbuf, -1, &lf, Gdiplus::RectF(14.0f, (float)curY + 2.0f, 20.0f, 20.0f), &sfCenterBadge, &textWhite);

            g.DrawString(h.domain.c_str(), -1, &itemFont, Gdiplus::PointF(40.0f, (float)curY + 3.0f), &textWhite);

            wchar_t tbuf[32];
            swprintf(tbuf, 32, L"%d:%02d %ls", (h.time.wHour % 12 == 0 ? 12 : h.time.wHour % 12), h.time.wMinute, (h.time.wHour >= 12 ? L"PM" : L"AM"));
            g.DrawString(tbuf, -1, &subFont, Gdiplus::RectF(14.0f, (float)curY + 4.0f, (float)(sbW - 28), 20.0f), &sfFar, &textMuted);

            curY += 30;
        }
    } else if (m_activeSidebarTab == SidebarTab::Bookmarks) {
        g.DrawString(L"FAVORITES", -1, &sectionHeaderFont, Gdiplus::PointF(14.0f, 126.0f), &headerTagBrush);

        int curY = 150;
        size_t skip=m_skip;
        for (const auto& b : m_bookmarks) {
            if (!matches(b.title,b.url)) continue;
            if (skip) {--skip;continue;}
            if (curY > height - 60) break;
            Gdiplus::SolidBrush bBrush(Gdiplus::Color(255, GetRValue(b.color), GetGValue(b.color), GetBValue(b.color)));
            fillRoundedRect(g, bBrush, Gdiplus::RectF(14.0f, (float)curY + 2.0f, 22.0f, 22.0f), 6.0f);

            wchar_t lbuf[2] = { b.letter, 0 };
            Gdiplus::Font lf(L"Segoe UI Variable Text", 9.0f, Gdiplus::FontStyleBold);
            Gdiplus::StringFormat sf;
            sf.SetAlignment(Gdiplus::StringAlignmentCenter);
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            Gdiplus::SolidBrush badgeInk(Gdiplus::Color(255,255,255,255));
            g.DrawString(lbuf, -1, &lf, Gdiplus::RectF(14.0f, (float)curY + 2.0f, 22.0f, 22.0f), &sf, &badgeInk);

            g.DrawString(b.title.c_str(), -1, &itemFont, Gdiplus::PointF(44.0f, (float)curY + 4.0f), m_visited.contains(visitedKey(b.url))?&visitedInk:&textWhite);
            curY += 34;
        }
    } else if (m_activeSidebarTab == SidebarTab::ReadingList) {
        g.DrawString(L"READING LIST", -1, &sectionHeaderFont, Gdiplus::PointF(14.0f, 126.0f), &headerTagBrush);

        int curY = 150;
        size_t skip=m_skip;
        for (const auto& r : m_readingList) {
            if (!matches(r.title,r.url)) continue;
            if (skip) {--skip;continue;}
            if (curY > height - 70) break;
            g.DrawString(r.title.c_str(), -1, &itemBoldFont, Gdiplus::PointF(14.0f, (float)curY), m_visited.contains(visitedKey(r.url))?&visitedInk:&textWhite);
            g.DrawString(r.excerpt.c_str(), -1, &subFont, Gdiplus::RectF(14.0f, (float)curY + 20.0f, (float)(sbW - 28), 32.0f), nullptr, &textMuted);
            curY += 58;
        }
    }

    // Settings Button at bottom of sidebar (Gear icon)
    Gdiplus::RectF setBtnF((float)m_btnSettings.left, (float)m_btnSettings.top,
                           (float)(m_btnSettings.right - m_btnSettings.left),
                           (float)(m_btnSettings.bottom - m_btnSettings.top));

    if (m_hoverSettings) {
        Gdiplus::SolidBrush hoverBrush(colors::ChromeBorder);
        fillRoundedRect(g, hoverBrush, setBtnF, 6.0f);
    }

    Gdiplus::Pen sepPen(colors::SidebarBorder, 1.0f);
    g.DrawLine(&sepPen, 12, (int)m_btnSettings.top - 6, sbW - 12, (int)m_btnSettings.top - 6);

    Gdiplus::Font gearFont(L"Segoe UI Symbol", 11.5f, Gdiplus::FontStyleRegular);
    g.DrawString(L"\x2699", -1, &gearFont, Gdiplus::PointF(setBtnF.X + 8.0f, setBtnF.Y + 4.0f), &textWhite);

    Gdiplus::Font setLabelFont(L"Segoe UI Variable Text", 9.5f, Gdiplus::FontStyleRegular);
    g.DrawString(L"Settings", -1, &setLabelFont, Gdiplus::PointF(setBtnF.X + 30.0f, setBtnF.Y + 6.0f), &textWhite);

    Gdiplus::StringFormat sfFar;
    sfFar.SetAlignment(Gdiplus::StringAlignmentFar);
    g.DrawString(L"\x203A", -1, &setLabelFont, Gdiplus::RectF(setBtnF.X, setBtnF.Y + 4.0f, setBtnF.Width - 8.0f, setBtnF.Height), &sfFar, &textMuted);
}

void Browser::paintDownloadsPopup(HDC hdc) {
    RECT client{};
    GetClientRect(m_hwndDownloadsPopup, &client);
    int popWidth = client.right - client.left;
    int popHeight = client.bottom - client.top;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, popWidth, popHeight);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    Gdiplus::Graphics g(memDC);
    g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    // Popover rounded background
    Gdiplus::SolidBrush bgBrush(colors::PopoverBg);
    fillRoundedRect(g, bgBrush, Gdiplus::RectF(0.0f, 0.0f, (float)popWidth, (float)popHeight), 12.0f);

    Gdiplus::Pen borderPen(colors::PopoverBorder, 1.0f);
    drawRoundedRect(g, borderPen, Gdiplus::RectF(0.0f, 0.0f, (float)popWidth - 1.0f, (float)popHeight - 1.0f), 12.0f);

    // Header
    Gdiplus::Font headerFont(L"Segoe UI Variable Text", 10.5f, Gdiplus::FontStyleBold);
    Gdiplus::SolidBrush textPrim(colors::TextPrimary);
    g.DrawString(L"Downloads", -1, &headerFont, Gdiplus::PointF(16.0f, 13.0f), &textPrim);

    Gdiplus::Font clearFont(L"Segoe UI Variable Text", 8.5f, Gdiplus::FontStyleRegular);
    Gdiplus::SolidBrush blueBrush(colors::AccentBlue);
    g.DrawString(L"Clear", -1, &clearFont, Gdiplus::PointF((float)popWidth - 48.0f, 15.0f), &blueBrush);

    const auto& items = DownloadsManager::instance().items();
    if (items.empty()) {
        Gdiplus::Font emptyFont(L"Segoe UI Variable Text", 9.0f, Gdiplus::FontStyleRegular);
        Gdiplus::SolidBrush muted(colors::TextSecondary);
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(L"No recent downloads", -1, &emptyFont, Gdiplus::RectF(0.0f, 48.0f, (float)popWidth, 30.0f), &sf, &muted);
    } else {
        int curY = 44;
        Gdiplus::Font nameFont(L"Segoe UI Variable Text", 8.5f, Gdiplus::FontStyleBold);
        Gdiplus::Font sizeFont(L"Segoe UI Variable Text", 7.5f, Gdiplus::FontStyleRegular);
        Gdiplus::SolidBrush subBrush(colors::TextSecondary);

        Gdiplus::StringFormat sfEllipsis;
        sfEllipsis.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfEllipsis.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        for (const auto& item : items) {
            if (curY > popHeight - 48) break;

            Gdiplus::SolidBrush cardBg(colors::AddressBg);
            fillRoundedRect(g, cardBg, Gdiplus::RectF(12.0f, (float)curY, (float)popWidth - 24.0f, 44.0f), 8.0f);

            // Apple Document Icon
            Gdiplus::SolidBrush docBg(colors::SidebarActiveSeg);
            fillRoundedRect(g, docBg, Gdiplus::RectF(18.0f, (float)curY + 9.0f, 18.0f, 24.0f), 3.0f);
            Gdiplus::Pen docPen(Gdiplus::Color(255, 110, 110, 120), 1.0f);
            drawRoundedRect(g, docPen, Gdiplus::RectF(18.0f, (float)curY + 9.0f, 18.0f, 24.0f), 3.0f);
            Gdiplus::Pen linePen(Gdiplus::Color(255, 150, 150, 160), 1.0f);
            g.DrawLine(&linePen, 22.0f, (float)curY + 16.0f, 30.0f, (float)curY + 16.0f);
            g.DrawLine(&linePen, 22.0f, (float)curY + 21.0f, 28.0f, (float)curY + 21.0f);

            // Item filename: width constrained so it never wraps or overflows
            float textW = (float)popWidth - 86.0f;
            g.DrawString(item.filename.c_str(), -1, &nameFont, Gdiplus::RectF(44.0f, (float)curY + 7.0f, textW, 15.0f), &sfEllipsis, &textPrim);

            wchar_t sbuf[64];
            if (item.state == DownloadState::Completed) {
                swprintf(sbuf, 64, L"Completed \x2022 %.1f MB", (item.totalBytes > 0 ? item.totalBytes : item.receivedBytes) / 1048576.0);
            } else if (item.state == DownloadState::InProgress) {
                if (item.totalBytes > 0) {
                    double pct = (double)item.receivedBytes / (double)item.totalBytes * 100.0;
                    swprintf(sbuf, 64, L"Downloading\x2026 %.1f / %.1f MB (%.0f%%)", item.receivedBytes / 1048576.0, item.totalBytes / 1048576.0, pct);
                } else {
                    swprintf(sbuf, 64, L"Downloading\x2026 %.1f MB", item.receivedBytes / 1048576.0);
                }
            } else if (item.state == DownloadState::Paused) {
                swprintf(sbuf, 64, L"Paused \x2022 %.1f MB", item.receivedBytes / 1048576.0);
            } else if (item.state == DownloadState::Cancelled) {
                swprintf(sbuf, 64, L"Cancelled");
            } else {
                swprintf(sbuf, 64, L"Failed");
            }
            g.DrawString(sbuf, -1, &sizeFont, Gdiplus::RectF(44.0f, (float)curY + 22.0f, textW, 13.0f), &sfEllipsis, &subBrush);

            // Mini progress bar for in-progress or paused downloads
            if (item.state == DownloadState::InProgress || item.state == DownloadState::Paused) {
                float barW = textW;
                float pct = 0.0f;
                if (item.totalBytes > 0) {
                    pct = (float)((double)item.receivedBytes / (double)item.totalBytes);
                    if (pct > 1.0f) pct = 1.0f;
                }
                Gdiplus::SolidBrush barBg(colors::SidebarSegment);
                fillRoundedRect(g, barBg, Gdiplus::RectF(44.0f, (float)curY + 36.0f, barW, 2.5f), 1.0f);
                if (pct > 0.0f) {
                    Gdiplus::SolidBrush barFill(item.state == DownloadState::Paused ? Gdiplus::Color(255, 255, 159, 10) : colors::AccentBlue);
                    fillRoundedRect(g, barFill, Gdiplus::RectF(44.0f, (float)curY + 36.0f, barW * pct, 2.5f), 1.0f);
                }
            }

            // Action button on right
            if (item.state == DownloadState::InProgress) {
                // Cancel button 'x'
                Gdiplus::Pen cancelPen(Gdiplus::Color(255, 160, 160, 170), 1.2f);
                g.DrawEllipse(&cancelPen, (float)popWidth - 34.0f, (float)curY + 14.0f, 15.0f, 15.0f);
                g.DrawLine(&cancelPen, (float)popWidth - 30.0f, (float)curY + 18.0f, (float)popWidth - 23.0f, (float)curY + 25.0f);
                g.DrawLine(&cancelPen, (float)popWidth - 23.0f, (float)curY + 18.0f, (float)popWidth - 30.0f, (float)curY + 25.0f);
            } else {
                // Safari Magnifying glass (reveal in Explorer)
                Gdiplus::Pen magPen(Gdiplus::Color(255, 160, 160, 170), 1.3f);
                g.DrawEllipse(&magPen, (float)popWidth - 33.0f, (float)curY + 14.0f, 9.0f, 9.0f);
                g.DrawLine(&magPen, (float)popWidth - 26.5f, (float)curY + 20.5f, (float)popWidth - 22.0f, (float)curY + 25.0f);
            }

            curY += 49;
        }
    }

    // Footer: Show All
    Gdiplus::Pen divPen(colors::PopoverBorder, 1.0f);
    g.DrawLine(&divPen, 0, popHeight - 34, popWidth, popHeight - 34);

    Gdiplus::Font footFont(L"Segoe UI Variable Text", 8.5f, Gdiplus::FontStyleRegular);
    Gdiplus::StringFormat footSf;
    footSf.SetAlignment(Gdiplus::StringAlignmentCenter);
    footSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    g.DrawString(L"Show All \x203A", -1, &footFont, Gdiplus::RectF(0.0f, (float)popHeight - 34.0f, (float)popWidth, 30.0f), &footSf, &blueBrush);

    BitBlt(hdc, 0, 0, popWidth, popHeight, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void Browser::onDownloadsPopupClick(POINT pt) {
    RECT client{};
    GetClientRect(m_hwndDownloadsPopup, &client);
    int popWidth = client.right - client.left;
    int popHeight = client.bottom - client.top;

    // Clear button
    if (pt.x >= popWidth - 60 && pt.x <= popWidth - 10 && pt.y >= 8 && pt.y <= 36) {
        DownloadsManager::instance().clearCompleted();
        if (DownloadsManager::instance().items().empty()) {
            m_downloadsPopoverOpen = false;
            ShowWindow(m_hwndDownloadsPopup, SW_HIDE);
        } else {
            InvalidateRect(m_hwndDownloadsPopup, nullptr, FALSE);
        }
        updateLayout();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    // "Show All" footer
    if (pt.y >= popHeight - 34) {
        toggleDownloadsPopover();
        createTab(L"chronos:downloads");
        return;
    }
    int curY = 44;
    const auto& items = DownloadsManager::instance().items();
    for (const auto& item : items) {
        if (curY > popHeight - 48) break;
        RECT itemRect{ 12, curY, popWidth - 12, curY + 44 };
        if (PtInRect(&itemRect, pt)) {
            // Right-side action button click
            if (pt.x >= popWidth - 44) {
                if (item.state == DownloadState::InProgress) {
                    WebView::cancelDownload(item.id);
                    InvalidateRect(m_hwndDownloadsPopup, nullptr, FALSE);
                    return;
                }
            }
            revealFileInExplorer(item.filePath);
            toggleDownloadsPopover();
            return;
        }
        curY += 49;
    }
}

LRESULT CALLBACK Browser::downloadsPopupProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = (Browser*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_NCCREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCT*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (self) self->paintDownloadsPopup(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{ (short)LOWORD(lParam), (short)HIWORD(lParam) };
        if (self) self->onDownloadsPopupClick(pt);
        return 0;
    }
    case WM_KILLFOCUS: {
        if (self) {
            self->m_downloadsPopoverOpen = false;
            ShowWindow(hwnd, SW_HIDE);
            InvalidateRect(self->m_hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (wParam == VK_ESCAPE) {
            if (self) {
                self->m_downloadsPopoverOpen = false;
                ShowWindow(hwnd, SW_HIDE);
                InvalidateRect(self->m_hwnd, nullptr, FALSE);
            }
            return 0;
        }
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void Browser::setHoveredLink(std::wstring key) {
    if (m_hoveredLink==key) return;
    bool redraw=m_visited.contains(key) || m_visited.contains(m_hoveredLink);
    m_hoveredLink=std::move(key);
    if (drive::env(L"SAFARI2_SILENT_TEST")==L"1")
        SetPropW(m_hwnd,L"S2TestHoverState",reinterpret_cast<HANDLE>(
            reinterpret_cast<size_t>(GetPropW(m_hwnd,L"S2TestHoverState")) | (size_t(1)<<(m_hoveredLink.empty()?0:(m_visited.contains(m_hoveredLink)?2:1)))));
    if (redraw) {
        RECT area{m_addressBarRect.right,8,m_btnShare.left,43};
        InvalidateRect(m_hwnd,&area,FALSE);
    }
}

void Browser::onMouseMove(POINT pt) {
    setHoveredLink({});
    m_lastMousePos = pt;

    if (m_isDraggingSidebar) {
        SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
        m_sidebarWidth = std::clamp((int)pt.x, 240, 560);
        handleResize();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }

    m_hoverTraffic = lightAt(pt);
    m_hoverSidebar = PtInRect(&m_btnSidebarToggle, pt);
    m_hoverBack = PtInRect(&m_btnNavBack, pt);
    m_hoverForward = PtInRect(&m_btnNavForward, pt);
    m_hoverFormat = PtInRect(&m_btnFormat, pt);
    m_hoverReload = PtInRect(&m_btnReload, pt);
    m_hoverDownloads = PtInRect(&m_btnDownloads, pt);
    m_hoverShare = PtInRect(&m_btnShare, pt);
    m_hoverNewTab = PtInRect(&m_btnNewTabToolbar, pt);
    m_hoverOverview = PtInRect(&m_btnOverview, pt);
    m_hoverSettings = (m_sidebarOpen && PtInRect(&m_btnSettings, pt));

    m_hoverTab = -1;
    m_hoverTabClose = -1;
    for (size_t i = 0; i < m_tabRects.size(); ++i) {
        if (PtInRect(&m_tabCloseRects[i], pt)) {
            m_hoverTabClose = (int)i;
        } else if (PtInRect(&m_tabRects[i], pt)) {
            m_hoverTab = (int)i;
        }
    }

    InvalidateRect(m_hwnd, nullptr, FALSE);
}

bool Browser::scrollSidebar(POINT pt,int delta){
    if(!m_sidebarOpen || !PtInRect(&m_sidebarRect,pt))return false;
    auto adjust=[&](const auto& items,int step){
        int total=int(std::count_if(items.begin(),items.end(),[&](const auto& item){return matches(item.title,item.url);}));
        int rows=std::max(1,(int(m_sidebarRect.bottom)-200)/step);
        m_skip=size_t(std::clamp(int(m_skip)+(delta<0?3:-3),0,std::max(0,total-rows)));
    };
    if(m_activeSidebarTab==SidebarTab::Bookmarks)adjust(m_bookmarks,34);
    else if(m_activeSidebarTab==SidebarTab::ReadingList)adjust(m_readingList,58);
    else adjust(historyRows(),30);
    InvalidateRect(m_hwnd,&m_sidebarRect,FALSE);return true;
}

void Browser::onSecondaryClick(POINT pt,bool middle) {
    for(size_t i=0;i<m_tabRects.size();i++) if(PtInRect(&m_tabRects[i],pt)) {
        if(middle){closeTab(i);return;}
        HMENU menu=CreatePopupMenu();
        AppendMenuW(menu,MF_STRING,1,L"Duplicate Tab");
        AppendMenuW(menu,MF_STRING,2,L"Close Tab");
        AppendMenuW(menu,MF_STRING|(m_closed.empty()?MF_GRAYED:0),3,L"Reopen Closed Tab");
        ClientToScreen(m_hwnd,&pt);
        int choice=TrackPopupMenu(menu,TPM_RETURNCMD,pt.x,pt.y,0,m_hwnd,nullptr);
        DestroyMenu(menu);
        if(choice==1 && i<m_tabs.size()){auto url=m_tabs[i].url;createTab(url);}
        if(choice==2)closeTab(i);
        if(choice==3 && !m_closed.empty()){auto url=m_closed.back();m_closed.pop_back();createTab(url);}
        return;
    }
    if(!m_sidebarOpen || pt.x>=m_sidebarWidth || pt.y<150 || pt.y>=m_sidebarRect.bottom-48)return;
    auto handle=[&](auto& list,int step,bool removable){
        int y=150;
        size_t skip=m_skip;
        for(auto it=list.begin();it!=list.end();++it){
            if(!matches(it->title,it->url))continue;
            if(skip){--skip;continue;}
            if(pt.y>=y && pt.y<y+step){
                auto url=it->url;
                if(middle){createTab(url);return;}
                HMENU menu=CreatePopupMenu();
                AppendMenuW(menu,MF_STRING,1,L"Open in New Tab");
                if(removable)AppendMenuW(menu,MF_STRING,2,L"Remove from List");
                ClientToScreen(m_hwnd,&pt);
                int pick=TrackPopupMenu(menu,TPM_RETURNCMD,pt.x,pt.y,0,m_hwnd,nullptr);
                DestroyMenu(menu);
                if(pick==1)createTab(url);
                if(pick==2 && removable){
                    std::erase_if(list,[&](auto& item){return item.url==url;});
                    m_skip=0;saveLibrary();InvalidateRect(m_hwnd,nullptr,FALSE);
                }
                return;
            }
            y+=step;
        }
    };
    if(m_activeSidebarTab==SidebarTab::Bookmarks)handle(m_bookmarks,34,true);
    else if(m_activeSidebarTab==SidebarTab::ReadingList)handle(m_readingList,58,true);
    else handle(historyRows(),30,false);
}

void Browser::onMouseDown(POINT pt) {
    if ((m_pressedLight = lightAt(pt))) {
        SetCapture(m_hwnd);
        InvalidateRect(m_hwnd,nullptr,FALSE);
        return;
    }

    // Sidebar splitter drag
    if (m_sidebarOpen && PtInRect(&m_sidebarSplitterRect, pt)) {
        m_isDraggingSidebar = true;
        SetCapture(m_hwnd);
        SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
        return;
    }

    // Sidebar Toggle
    if (PtInRect(&m_btnSidebarToggle, pt)) {
        toggleSidebar();
        return;
    }

    // Back / Forward Nav
    if (PtInRect(&m_btnNavBack, pt)) {
        if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].webView) {
            m_tabs[m_activeTab].webView->goBack();
        }
        return;
    }
    if (PtInRect(&m_btnNavForward, pt)) {
        if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].webView) {
            m_tabs[m_activeTab].webView->goForward();
        }
        return;
    }

    // Reload
    if (PtInRect(&m_btnReload, pt)) {
        if(m_activeTab<m_tabs.size() && m_tabs[m_activeTab].isLoading){m_tabs[m_activeTab].webView->stop();return;}
        if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].webView) {
            m_tabs[m_activeTab].webView->reload();
        }
        return;
    }

    // aA Format Menu
    if (PtInRect(&m_btnFormat, pt)) {
        HMENU hMenu = CreatePopupMenu();
        double tabZoom=m_activeTab<m_tabs.size()?m_tabs[m_activeTab].webView->pageZoom():1.0;
        int zoomPercent = (int)std::round(tabZoom * 100.0);
        wchar_t zoomLabel[64];
        swprintf_s(zoomLabel, L"Zoom Level: %d%%", zoomPercent);

        AppendMenuW(hMenu, MF_STRING | MF_GRAYED, 0, zoomLabel);
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, 101, L"Zoom In (+15%)");
        AppendMenuW(hMenu, MF_STRING, 102, L"Actual Size (100%)");
        AppendMenuW(hMenu, MF_STRING, 103, L"Zoom Out (-15%)");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING | (m_settings.showFullUrl ? MF_CHECKED : MF_UNCHECKED), 104, L"Show Full Website Address");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu,MF_STRING,105,L"Settings\x2026\tCtrl+,");
        AppendMenuW(hMenu,MF_STRING,106,L"Choose iCloud Drive Visits Folder\x2026");
        if(!m_drive.root.empty()) AppendMenuW(hMenu,MF_STRING,107,L"Turn Off History Exchange");
        AppendMenuW(hMenu,MF_STRING|(m_history.empty()?MF_GRAYED:0),109,L"Export Recent History for Safari\x2026");
        if (drive::env(L"SAFARI2_DRIVE_DIR").empty())
            AppendMenuW(hMenu,MF_STRING,110,m_readingShare.writer.empty()?L"Share Reading List with Safari\x2026":L"Stop Reading List Sharing\x2026");
        if (drive::env(L"SAFARI2_DRIVE_DIR").empty()){
            AppendMenuW(hMenu,MF_STRING,111,m_phone.root.empty()?L"Show Links from Shortcuts\x2026":L"Stop Showing Links from Shortcuts");
            if(m_readingShare.writer.empty())AppendMenuW(hMenu,MF_STRING,112,L"Send Reading List to Shortcuts\x2026");
        }
        AppendMenuW(hMenu,MF_STRING,108,L"Find in Page\tCtrl+F");

        POINT screenPt{ m_btnFormat.left, m_btnFormat.bottom + 4 };
        ClientToScreen(m_hwnd, &screenPt);

        int cmd = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, screenPt.x, screenPt.y, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);

        if(cmd>=101 && cmd<=103 && m_activeTab<m_tabs.size()) {
            double next=cmd==102?1.0:std::clamp(tabZoom+(cmd==101?0.15:-0.15),0.5,3.0);
            m_tabs[m_activeTab].webView->setPageZoom(next);
        } else if (cmd == 104) {
            m_settings.showFullUrl = !m_settings.showFullUrl;
            saveLibrary();
            InvalidateRect(m_hwnd, &m_addressBarRect, FALSE);
        } else if (cmd == 105) {
            navigate(L"chronos:settings");
        } else if (cmd==106 || cmd==107) {
            configureExchange(cmd==107);
        } else if(cmd==111) {
            configurePhone();
        } else if(cmd==112) {
            configureReading(true);
        } else if(cmd==110) {
            configureReading();
        } else if(cmd==109 && drive::env(L"SAFARI2_SILENT_TEST")!=L"1") {
            if (MessageBoxW(m_hwnd,
                L"Export up to 200 recent addresses and titles, including received visits?\n\n"
                L"Full URLs may include search terms and private links. Choose an unshared folder. "
                L"The file is readable by anyone with access to that folder.",
                L"Export History for Safari",MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
            auto folder=choosePrivateFolder(m_hwnd,L"Save a new history folder in a private location");
            if (folder.empty()) return;
            auto file=apple::save(folder,m_history);
            if (file.empty()) {
                MessageBoxW(m_hwnd,L"No eligible visits or the folder could not be written.",L"History Export",MB_OK);
            } else {
                auto msg=L"Saved "+file.wstring()+L"\n\nOn iPhone, open Settings > Apps > Safari > Import. "
                    L"Choose History.json. Importing changes your Safari history. Delete the export when finished.";
                MessageBoxW(m_hwnd,msg.c_str(),L"History Export",MB_OK);
            }
        } else if(cmd==108) {
            openFind();
        }
        return;
    }

    // Address Bar click -> show edit control
    if (PtInRect(&m_addressBarRect, pt)) {
        m_finding=false;
        int x = m_addressBarRect.left + 50;
        int y = m_addressBarRect.top + 7;
        int w = (m_addressBarRect.right - m_addressBarRect.left) - 90;
        int h = 20;

        SetWindowPos(m_editAddress, HWND_TOP, x, y, w, h, SWP_SHOWWINDOW);
        std::wstring curUrl = (m_activeTab < m_tabs.size()) ? m_tabs[m_activeTab].url : L"";
        if (curUrl == L"chronos:start" || curUrl == L"safari:start") curUrl = L"";
        SetWindowTextW(m_editAddress, curUrl.c_str());
        SetFocus(m_editAddress);
        SendMessageW(m_editAddress, EM_SETSEL, 0, -1);
        return;
    }

    // Downloads Button
    bool hasAnyDownloads = !DownloadsManager::instance().items().empty();
    if (hasAnyDownloads && PtInRect(&m_btnDownloads, pt)) {
        toggleDownloadsPopover();
        return;
    }

    // Share Button
    if (PtInRect(&m_btnShare, pt)) {
        HMENU hMenu = CreatePopupMenu();
        AppendMenuW(hMenu, MF_STRING, 5001, L"Copy Link");
        AppendMenuW(hMenu, MF_STRING, 5002, L"Add to Bookmarks");
        AppendMenuW(hMenu, MF_STRING, 5003, L"Add to Reading List");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, 5004, L"Email This Page\x2026");

        POINT screenPt = pt;
        ClientToScreen(m_hwnd, &screenPt);
        int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, screenPt.x, screenPt.y + 10, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);

        std::wstring curUrl = (m_activeTab < m_tabs.size()) ? m_tabs[m_activeTab].url : L"";
        std::wstring curTitle = (m_activeTab < m_tabs.size()) ? m_tabs[m_activeTab].title : L"";

        if (cmd == 5001 && !curUrl.empty()) {
            if (OpenClipboard(m_hwnd)) {
                EmptyClipboard();
                size_t len = (curUrl.size() + 1) * sizeof(wchar_t);
                HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, len);
                if (hMem) {
                    memcpy(GlobalLock(hMem), curUrl.c_str(), len);
                    GlobalUnlock(hMem);
                    SetClipboardData(CF_UNICODETEXT, hMem);
                }
                CloseClipboard();
            }
        } else if (cmd == 5002 && !curUrl.empty()) {
            saveCurrent(false);
        } else if (cmd==5003) {
            saveCurrent(true);
        } else if (cmd == 5004 && !curUrl.empty()) {
            std::wstring mailto = L"mailto:?subject=" + curTitle + L"&body=" + curUrl;
            ShellExecuteW(nullptr, L"open", mailto.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return;
    }

    // New Tab Toolbar (+)
    if (PtInRect(&m_btnNewTabToolbar, pt)) {
        createTab(getDefaultTabUrl());
        return;
    }

    // Tab Overview (Show All Tabs - Tab Switcher)
    if (PtInRect(&m_btnOverview, pt)) {
        HMENU hMenu = CreatePopupMenu();
        for (size_t i = 0; i < m_tabs.size(); ++i) {
            UINT flags = MF_STRING;
            if (i == m_activeTab) flags |= MF_CHECKED;
            std::wstring label = std::to_wstring(i + 1) + L". " + (m_tabs[i].title.empty() ? L"Untitled" : m_tabs[i].title);
            AppendMenuW(hMenu, flags, (UINT_PTR)(6000 + i), label.c_str());
        }
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, 6999, L"+ New Tab");

        POINT screenPt = pt;
        ClientToScreen(m_hwnd, &screenPt);
        int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN, screenPt.x + 20, screenPt.y + 10, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);

        if (cmd >= 6000 && (size_t)(cmd - 6000) < m_tabs.size()) {
            selectTab(cmd - 6000);
        } else if (cmd == 6999) {
            createTab(getDefaultTabUrl());
        }
        return;
    }

    // Tab Bar click
    for (size_t i = 0; i < m_tabRects.size(); ++i) {
        if (PtInRect(&m_tabCloseRects[i], pt)) {
            closeTab(i);
            return;
        }
        if (PtInRect(&m_tabRects[i], pt)) {
            selectTab(i);
            return;
        }
    }

    // New Tab in Bar (+)
    if (PtInRect(&m_btnNewTabInBar, pt)) {
        createTab(getDefaultTabUrl());
        return;
    }

    // Sidebar Segments click & Settings click
    if (m_sidebarOpen) {
        if (PtInRect(&m_btnSettings, pt)) {
            navigate(L"chronos:settings");
            return;
        }
        if (m_editSidebarSearch && PtInRect(&m_sidebarSearchRect,pt)) {
            ShowWindow(m_editSidebarSearch,SW_SHOW);
            SetFocus(m_editSidebarSearch);
            return;
        }
        if (PtInRect(&m_segBookmarksRect,pt)) { toggleSidebar(); return; }
        if (PtInRect(&m_segReadingRect,pt) || PtInRect(&m_segHistoryRect,pt)) {
            HMENU menu=CreatePopupMenu();
            const wchar_t* labels[]={L"Bookmarks",L"Reading List",L"History"};
            for(int i=0;i<3;++i) AppendMenuW(menu,MF_STRING|(int(m_activeSidebarTab)==i?MF_CHECKED:0),i+1,labels[i]);
            POINT anchor{12,80}; ClientToScreen(m_hwnd,&anchor);
            int pick=TrackPopupMenu(menu,TPM_RETURNCMD,anchor.x,anchor.y,0,m_hwnd,nullptr);
            DestroyMenu(menu);
            if(pick>0 && pick<=3) {m_activeSidebarTab=SidebarTab(pick-1);m_sidebarSearchQuery.clear();m_skip=0;if(m_editSidebarSearch) SetWindowTextW(m_editSidebarSearch,L"");}
            InvalidateRect(m_hwnd,nullptr,FALSE);
            return;
        }
        if (m_activeSidebarTab == SidebarTab::History && PtInRect(&m_btnClearHistoryRect, pt)) {
            m_history.clear(); m_visited.clear(); m_results.clear(); m_resultQuery.clear(); updateStartPages(); m_skip=0; m_closed.clear(); m_cleared=drive::now();
            if (auto ctx=WebKitHost::instance().context()) WKContextClearVisitedLinks(ctx);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }

        // Bookmark list item click
        if (m_activeSidebarTab == SidebarTab::Bookmarks) {
            int curY = 150;
        size_t skip=m_skip;
            for (const auto& b : m_bookmarks) {
            if (!matches(b.title,b.url)) continue;
            if (skip) {--skip;continue;}
                RECT r{ 12, curY, m_sidebarWidth - 12, curY + 32 };
                if (PtInRect(&r, pt)) {
                    navigate(b.url);
                    return;
                }
                curY += 34;
            }
        } else if (m_activeSidebarTab == SidebarTab::ReadingList) {
            int curY = 150;
        size_t skip=m_skip;
            for (const auto& r : m_readingList) {
            if (!matches(r.title,r.url)) continue;
            if (skip) {--skip;continue;}
                RECT rect{ 12, curY, m_sidebarWidth - 12, curY + 54 };
                if (PtInRect(&rect, pt)) {
                    navigate(r.url);
                    return;
                }
                curY += 58;
            }
        } else if (m_activeSidebarTab == SidebarTab::History) {
            int curY = 150;
        size_t skip=m_skip;
            for (const auto& h : historyRows()) {
            if (!matches(h.title,h.url)) continue;
            if (skip) {--skip;continue;}
                RECT r{ 12, curY, m_sidebarWidth - 12, curY + 28 };
                if (PtInRect(&r, pt)) {
                    navigate(h.url);
                    return;
                }
                curY += 30;
            }
        }
    }

    // Downloads Popover clicks
    if (m_downloadsPopoverOpen) {
        if (PtInRect(&m_btnClearDownloadsRect, pt)) {
            DownloadsManager::instance().clearCompleted();
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
        if (PtInRect(&m_btnOpenFolderRect, pt)) {
            revealFileInExplorer(L"");
            m_downloadsPopoverOpen = false;
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
    }
}

int Browser::lightAt(POINT pt) const {
    int id = 0;
    for (RECT r : {m_btnTrafficClose,m_btnTrafficMin,m_btnTrafficMax}) {
        ++id;
        InflateRect(&r, 3, 4);
        if (PtInRect(&r,pt)) return id;
    }
    return 0;
}

void Browser::toggleFullScreen() {
    if (m_fullScreen) {
        m_fullScreen = false;
        SetWindowLongPtrW(m_hwnd,GWL_STYLE,m_normalStyle);
        SetWindowPlacement(m_hwnd,&m_normalPlacement);
        SetWindowPos(m_hwnd,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
        return;
    }
    MONITORINFO info{sizeof(MONITORINFO)};
    if (!GetMonitorInfoW(MonitorFromWindow(m_hwnd,MONITOR_DEFAULTTONEAREST),&info)
        || !GetWindowPlacement(m_hwnd,&m_normalPlacement)) return;
    m_normalStyle = GetWindowLongPtrW(m_hwnd,GWL_STYLE);
    if (IsZoomed(m_hwnd)) ShowWindow(m_hwnd,SW_RESTORE);
    m_fullScreen = true;
    SetWindowLongPtrW(m_hwnd,GWL_STYLE,(m_normalStyle & ~WS_OVERLAPPEDWINDOW)|WS_POPUP);
    auto r = info.rcMonitor;
    SetWindowPos(m_hwnd,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED);
}

void Browser::onMouseUp(POINT pt) {
    if (m_pressedLight) {
        int id = m_pressedLight;
        m_pressedLight = 0;
        ReleaseCapture();
        InvalidateRect(m_hwnd,nullptr,FALSE);
        if (lightAt(pt)!=id) return;
        if (id==1) PostMessageW(m_hwnd,WM_CLOSE,0,0);
        else if (id==2) ShowWindow(m_hwnd,SW_MINIMIZE);
        else if (!m_fullScreen && (GetKeyState(VK_MENU)&0x8000))
            ShowWindow(m_hwnd,IsZoomed(m_hwnd)?SW_RESTORE:SW_MAXIMIZE);
        else toggleFullScreen();
        return;
    }
    if (m_isDraggingSidebar) {
        m_isDraggingSidebar = false;
        ReleaseCapture();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void Browser::onMouseLeave() {
    m_hoverTraffic = 0;
    m_hoverBack = false;
    m_hoverForward = false;
    m_hoverFormat = false;
    m_hoverReload = false;
    m_hoverSettings = false;
    m_hoverTab = -1;
    m_hoverTabClose = -1;
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

bool Browser::onSetCursor() {
    if (m_isDraggingSidebar || (m_sidebarOpen && PtInRect(&m_sidebarSplitterRect, m_lastMousePos))) {
        SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
        return true;
    }
    return false;
}

void Browser::openFind(){
            if(!m_finding) {
                POINT pt{(m_addressBarRect.left+m_addressBarRect.right)/2,24};
                onMouseDown(pt);
                m_finding=true;
                SetWindowTextW(m_editAddress,m_findText.c_str());
                SendMessageW(m_editAddress,EM_SETSEL,0,-1);
            }
            SetFocus(m_editAddress);
}

bool Browser::onKeyDown(WPARAM key) {
    const bool ctrl=GetKeyState(VK_CONTROL)&0x8000;
    const bool shift=GetKeyState(VK_SHIFT)&0x8000;
    if(m_activeTab<m_tabs.size()) {
        auto& v=m_tabs[m_activeTab].webView;
        if (key==VK_ESCAPE && !m_findText.empty() && !m_finding && !m_fullScreen && GetFocus()!=m_editAddress && GetFocus()!=m_editSidebarSearch) {
            v->find(L"");m_findText.clear();return true;
        }
        if (ctrl && key=='F') { openFind();return true; }
        if ((key==VK_F3 || (ctrl && key=='G')) && !m_findText.empty()) { v->find(m_findText,shift);return true; }
        if(key==VK_ESCAPE && m_finding) {
            v->find(L"");m_finding=false;ShowWindow(m_editAddress,SW_HIDE);v->setFocus();return true;
        }
        if (ctrl && shift && key=='T') {
            if (!m_closed.empty()) {
                auto url=m_closed.back();m_closed.pop_back();createTab(url);
            }
            return true;
        }
        if(ctrl && key=='D') {saveCurrent(shift);return true;}
        if(ctrl && key=='H') {showSection(SidebarTab::History);return true;}
        if(ctrl && key=='B') {showSection(SidebarTab::Bookmarks);return true;}
        if(ctrl && key=='J') {createTab(L"chronos:downloads");return true;}
        if(ctrl && key==VK_OEM_COMMA) {createTab(L"chronos:settings");return true;}
        if(key==VK_F5) {v->reload();return true;}
        if (ctrl && (key=='0'||key==VK_OEM_PLUS||key==VK_ADD||key==VK_OEM_MINUS||key==VK_SUBTRACT)){
            double delta=(key==VK_ADD||key==VK_OEM_PLUS)?0.1:-0.1;
            v->setPageZoom(key=='0'?1.:std::clamp(v->pageZoom()+delta,0.5,3.0));return true;
        }
    }
    if (key==VK_F11 || (key==VK_ESCAPE && m_fullScreen)) { toggleFullScreen(); return true; }
    if ((GetKeyState(VK_MENU)&0x8000) && m_activeTab<m_tabs.size() && m_tabs[m_activeTab].webView) {
        if (key==VK_LEFT) { m_tabs[m_activeTab].webView->goBack(); return true; }
        if (key==VK_RIGHT) { m_tabs[m_activeTab].webView->goForward(); return true; }
    }
    if (GetKeyState(VK_CONTROL)&0x8000) {
        if (key=='M') { ShowWindow(m_hwnd,SW_MINIMIZE); return true; }
        if (key=='S' && (GetKeyState(VK_SHIFT)&0x8000)) { toggleSidebar(); return true; }
        size_t n=m_tabs.size();
        if (n && key==VK_TAB) { selectTab((m_activeTab+((GetKeyState(VK_SHIFT)&0x8000)?n-1:1))%n); return true; }
        if (n && key>='1' && key<='9') {
            size_t idx=key=='9'?n-1:key-'1';
            if (idx<n) selectTab(idx);
            return true;
        }
    }
    if (GetKeyState(VK_CONTROL) & 0x8000) {
        if (key == 'T') {
            createTab(getDefaultTabUrl());
            if(m_activeTab<m_tabs.size() && (m_tabs[m_activeTab].url==L"chronos:start" || m_tabs[m_activeTab].url==L"about:blank"))
                onMouseDown({(m_addressBarRect.left+m_addressBarRect.right)/2,24});
            return true;
        }
        if (key == 'W') {
            closeTab(m_activeTab);
            return true;
        }
        if (key == 'R') {
            if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].webView) {
                m_tabs[m_activeTab].webView->reload();
            }
            return true;
        }
        if (key == 'L') {
            POINT pt{ (m_addressBarRect.left+m_addressBarRect.right)/2, m_addressBarRect.top + 10 };
            onMouseDown(pt);
            return true;
        }
    }
    return false;
}

bool Browser::isHitInteractive(POINT pt) const {
    if (lightAt(pt)) return true;
    if (PtInRect(&m_btnSidebarToggle, pt)) return true;
    if (PtInRect(&m_btnNavBack, pt)) return true;
    if (PtInRect(&m_btnNavForward, pt)) return true;
    if (PtInRect(&m_btnFormat, pt)) return true;
    if (PtInRect(&m_addressBarRect, pt)) return true;
    if (PtInRect(&m_btnReload, pt)) return true;
    if (!DownloadsManager::instance().items().empty() && PtInRect(&m_btnDownloads, pt)) return true;
    if (PtInRect(&m_btnShare, pt)) return true;
    if (PtInRect(&m_btnNewTabToolbar, pt)) return true;
    if (PtInRect(&m_btnOverview, pt)) return true;

    // Tab bar area is interactive
    if (pt.y >= 50 && pt.y < 86) return true;

    // Downloads Popover
    if (m_downloadsPopoverOpen && PtInRect(&m_downloadsPopoverRect, pt)) return true;

    // Sidebar & Splitter
    if (m_sidebarOpen && (PtInRect(&m_sidebarRect, pt) || PtInRect(&m_sidebarSplitterRect, pt))) return true;

    return false;
}

void Browser::indexVisit(const std::wstring& url,long long stamp) {
    if (url.empty()) return;
    m_resultQuery.clear();
    m_visited.record(url,stamp);
}

// Keep the recent list small. Search all indexed URLs only when the query
// or history changes, with the same results for drawing, scrolling and clicks.
std::vector<HistoryItem>& Browser::historyRows() {
    if (m_sidebarSearchQuery.empty()) return m_history;
    if (m_resultQuery==m_sidebarSearchQuery) return m_results;
    m_resultQuery=m_sidebarSearchQuery;
    m_results.clear();
    std::unordered_set<std::wstring> recent;
    for (auto& h:m_history) {
        recent.insert(h.url);
        if (matches(h.title,h.url)) m_results.push_back(h);
    }
    if (m_results.size()==200) return m_results;
    using Entry=decltype(m_visited)::value_type;
    std::vector<const Entry*> older;
    for (auto& entry:m_visited) {
        if (!recent.contains(entry.first) && matches({},entry.first))
            older.push_back(&entry);
    }
    size_t count=std::min(200-m_results.size(),older.size());
    std::partial_sort(older.begin(),older.begin()+count,older.end(),[](auto a,auto b){
        if(a->second!=b->second) return a->second>b->second;
        return a->first<b->first;
    });
    for(size_t i=0;i<count;++i) {
        auto& [url,stamp]=*older[i];
        HistoryItem h{};
        h.url=url;h.title=h.domain=extractDomain(url);h.stamp=stamp;
        ULARGE_INTEGER ticks{};
        ticks.QuadPart=116444736000000000ULL+stamp*10ULL;
        FILETIME utc{ticks.LowPart,ticks.HighPart},local{};
        if(FileTimeToLocalFileTime(&utc,&local) && FileTimeToSystemTime(&local,&h.time))
            m_results.push_back(std::move(h));
    }
    return m_results;
}

// Explicit Tab completion never sends a request. Enter still confirms navigation.
bool Browser::completeAddress(HWND edit) const {
    if (m_finding || edit!=m_editAddress) return false;
    const int length=GetWindowTextLengthW(edit);
    if (length<2 || length>=2047) return false;
    wchar_t input[2048]{};
    GetWindowTextW(edit,input,2048);
    std::wstring_view prefix(input);
    if(prefix.find_first_of(L" \t\r\n")!=prefix.npos) return false;
    const std::wstring* best=nullptr;
    long long latest=0;
    for (auto& [url,stamp]:m_visited) {
        if(url.size()>2047 || stamp<latest || (!url.starts_with(L"https://") && !url.starts_with(L"http://"))) continue;
        std::wstring_view address(url);
        if(prefix.find(L"://")==prefix.npos) {
            address.remove_prefix(url.starts_with(L"https://")?8:7);
            if(address.starts_with(L"www.") && !prefix.starts_with(L"www.")) address.remove_prefix(4);
        }
        if(address.size()<prefix.size() || CompareStringOrdinal(address.data(),length,input,length,TRUE)!=CSTR_EQUAL) continue;
        if(!best || stamp>latest || url<*best) {best=&url;latest=stamp;}
    }
    if(!best) return false;
    SetWindowTextW(edit,best->c_str());
    SendMessageW(edit,EM_SETSEL,best->size(),best->size());
    return true;
}

void Browser::searchChanged(HWND input) {
    if (!input || input!=m_editSidebarSearch) return;
    wchar_t query[257]{};
    GetWindowTextW(input,query,257);
    m_sidebarSearchQuery=query;m_skip=0;
    InvalidateRect(m_hwnd,nullptr,FALSE);
}

LRESULT CALLBACK Browser::searchSubclassProc(HWND hwnd,UINT msg,WPARAM key,LPARAM p) {
    auto self=reinterpret_cast<Browser*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!self || !self->m_origSearchProc) return DefWindowProcW(hwnd,msg,key,p);
    if (msg==WM_KEYDOWN && (key==VK_ESCAPE || key==VK_RETURN)) {
        if (key==VK_ESCAPE) SetWindowTextW(hwnd,L"");
        SetFocus(self->m_hwnd);
        return 0;
    }
    if (msg==WM_KILLFOCUS) ShowWindow(hwnd,SW_HIDE);
    return CallWindowProcW(self->m_origSearchProc,hwnd,msg,key,p);
}

LRESULT CALLBACK Browser::editSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = (Browser*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    if (msg == WM_KEYDOWN) {
        if (wParam==VK_TAB && self && !(GetKeyState(VK_CONTROL)&0x8000) &&
            !(GetKeyState(VK_SHIFT)&0x8000) && self->completeAddress(hwnd)) return 0;
        if (wParam == VK_RETURN) {
            wchar_t buffer[2048] = { 0 };
            GetWindowTextW(hwnd, buffer, 2048);
            if(self && self->m_finding && self->m_activeTab<self->m_tabs.size()){
                self->m_findText=buffer;
                self->m_tabs[self->m_activeTab].webView->find(buffer,GetKeyState(VK_SHIFT)&0x8000);
            } else if (self) self->navigate(buffer);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            ShowWindow(hwnd, SW_HIDE);
            if (self && self->m_activeTab < self->m_tabs.size() && self->m_tabs[self->m_activeTab].webView) {
                self->m_tabs[self->m_activeTab].webView->setFocus();
            }
            return 0;
        }
    }
    if (msg == WM_KILLFOCUS) {
        if (self) self->m_finding=false;
        ShowWindow(hwnd, SW_HIDE);
        if (self) InvalidateRect(self->m_hwnd, nullptr, FALSE);
    }

    if(msg==WM_CHAR && (wParam==VK_RETURN || wParam==VK_ESCAPE || wParam==VK_TAB))return 0;
    return CallWindowProcW(self->m_origEditProc, hwnd, msg, wParam, lParam);
}

void Browser::onProgressTimer() {
    if (m_activeTab < m_tabs.size() && m_tabs[m_activeTab].isLoading) {
        InvalidateRect(m_hwnd, &m_addressBarRect, FALSE);
    } else {
        KillTimer(m_hwnd, 2002);
    }
}

} // namespace safari
