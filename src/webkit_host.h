#pragma once

#include <windows.h>
// WinCairo's MSVC headers declare a 32-bit pid_t. Keep it separate from MinGW's native type.
#ifdef __MINGW32__
#include <sys/types.h>
#define pid_t WebKitWinPid
#endif
#include <WebKit/WKBase.h>
#include <WebKit/WKBaseWin.h>
#ifdef __MINGW32__
#undef pid_t
#endif
#include <WebKit/WKType.h>
#include <string>
#include <functional>
#include <memory>

namespace safari {

class WebKitHost {
public:
    static WebKitHost& instance();

    bool initialize();
    void shutdown();

    WKWebsiteDataStoreRef dataStore() const { return m_store; }
    WKContextRef context() const { return m_context; }

private:
    WebKitHost() = default;
    ~WebKitHost() = default;

    WKWebsiteDataStoreRef m_store=nullptr;
    WKContextRef m_context = nullptr;
    bool m_initialized = false;
};

class WebView {
public:
    WebView();
    ~WebView();

    bool create(HWND parent, const RECT& bounds,WKPageConfigurationRef supplied=nullptr);
    WKPageRef page() const { return m_page; }
    void destroy();

    HWND window() const;
    void setBounds(const RECT& bounds);
    void setVisible(bool visible);
    void setFocus();

    void loadUrl(const std::wstring& url);
    void loadHtml(const std::string& html, const std::string& baseUrl = "chronos:start");

    void goBack();
    void goForward();
    void reload();
    void stop();
    void find(const std::wstring& text,bool backwards=false);
    static void cancelDownload(uint64_t id);

    bool canGoBack() const;
    bool canGoForward() const;
    double estimatedProgress() const;
    void setPageZoom(double factor);
    double pageZoom() const;

    std::wstring title() const;
    std::wstring url() const;

    // Callbacks
    std::function<void(const std::wstring&)> onTitleChanged;
    std::function<void(const std::wstring&)> onUrlChanged;
    std::function<void(const std::wstring&)> onVisitFinished;
    std::function<void(const std::wstring&)> onLinkHovered;
    std::function<void(double)> onProgressChanged;
    std::function<void(bool)> onMediaFullscreen;
    std::function<void(bool loading)> onLoadingChanged;
    std::function<void()> onNavStateChanged;
    std::function<WKPageRef(WKPageConfigurationRef)> onNewPage;

private:
    std::shared_ptr<struct MediaTab> media;
    std::wstring mediaForward;
    RECT frame{};
    bool shown=false;
    bool openMedia(const std::wstring&);
    void leaveMedia();
    WKViewRef m_view = nullptr;
    WKPageRef m_page = nullptr;
    HWND m_parent = nullptr;
    bool m_isLoading = false;
    std::wstring m_failedUrl;

    void setupNavigationClient();

    static void didStartProvisionalNavigation(WKPageRef page, WKNavigationRef navigation, WKTypeRef userData, const void* clientInfo);
    static void didCommitNavigation(WKPageRef page, WKNavigationRef navigation, WKTypeRef userData, const void* clientInfo);
    static void didFinishNavigation(WKPageRef page, WKNavigationRef navigation, WKTypeRef userData, const void* clientInfo);
    static void didFailNavigation(WKPageRef page, WKNavigationRef navigation, WKErrorRef error, WKTypeRef userData, const void* clientInfo);

};

} // namespace safari
