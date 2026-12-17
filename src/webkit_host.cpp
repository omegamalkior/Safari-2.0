#include "webkit_host.h"
#include "util.h"
#include "downloads.h"
#include <WebKit/WKView.h>
#include <WebKit/WKPage.h>
#include <WebKit/WKPageStateClient.h>
#include <WebKit/WKPagePrivate.h>
#include <WebKit/WKContext.h>
#include <WebKit/WKContextHistoryClient.h>
#include "drive.h"
#include <WebKit/WKFrameInfoRef.h>
#include "media_tab.h"
#include <WebKit/WKWebsiteDataStoreRef.h>
#include <WebKit/WKWebsiteDataStoreConfigurationRef.h>
#include <WebKit/WKPageUIClient.h>
#include <WebKit/WKPageConfigurationRef.h>
#include <WebKit/WKPreferencesRef.h>
#include <WebKit/WKPreferencesRefPrivate.h>
#include <WebKit/WKUserScriptRef.h>
#include <WebKit/WKUserContentControllerRef.h>
#include <WebKit/WKUserScriptInjectionTime.h>
#include <WebKit/WKURL.h>
#include <WebKit/WKHitTestResultRef.h>
#include <WebKit/WKString.h>
#include <WebKit/WKType.h>
#include <WebKit/WKErrorRef.h>
#include <WebKit/WKFramePolicyListener.h>
#include <WebKit/WKNavigationResponseRef.h>
#include <WebKit/WKURLResponse.h>
#include <WebKit/WKDownloadRef.h>
#include <WebKit/WKDownloadClient.h>
#include <WebKit/WKNavigationActionRef.h>
#include <WebKit/WKURLRequest.h>
#include <WebKit/WKFindOptions.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <vector>
#include <WebKit/WKArray.h>
#include <WebKit/WKOpenPanelParametersRef.h>
#include <WebKit/WKOpenPanelResultListener.h>
#include <filesystem>
#include <map>
#include <algorithm>

namespace safari {

static std::wstring wkStringToWString(WKStringRef str) {
    if (!str) return {};
    size_t maxBytes = WKStringGetMaximumUTF8CStringSize(str);
    if (maxBytes == 0) return {};
    std::string utf8(maxBytes, 0);
    size_t actual = WKStringGetUTF8CString(str, utf8.data(), maxBytes);
    if (actual > 0) {
        utf8.resize(actual - 1);
        return toUtf16(utf8);
    }
    return {};
}

WebKitHost& WebKitHost::instance() {
    static WebKitHost s_host;
    return s_host;
}

static void configurePreferences(WKPreferencesRef prefs) {
    if (!prefs) return;
    WKPreferencesSetDeveloperExtrasEnabled(prefs, true);
    WKPreferencesSetJavaScriptEnabled(prefs, true);
    WKPreferencesSetWebAudioEnabled(prefs, true);
    WKPreferencesSetMediaCapabilitiesEnabled(prefs, true);
    WKPreferencesSetAllowMediaContentTypesRequiringHardwareSupportAsFallback(prefs, true);

    // Media & video playback permissions for YouTube / HTML5 streaming
    WKPreferencesSetMediaPlaybackAllowsInline(prefs, true);
    WKPreferencesSetInlineMediaPlaybackRequiresPlaysInlineAttribute(prefs, false);
    WKPreferencesSetMediaPlaybackRequiresUserGesture(prefs, false);
    WKPreferencesSetVideoPlaybackRequiresUserGesture(prefs, false);
    WKPreferencesSetAudioPlaybackRequiresUserGesture(prefs, true);
    WKPreferencesSetMainContentUserGestureOverrideEnabled(prefs, false);
    WKPreferencesSetMediaUserGestureInheritsFromDocument(prefs, true);
    WKPreferencesSetAllowsPictureInPictureMediaPlayback(prefs, true);
    WKPreferencesSetMediaPreloadingEnabled(prefs, true);
    WKPreferencesSetInvisibleMediaAutoplayPermitted(prefs, false);
    WKPreferencesSetMediaSourceEnabled(prefs, true);
    WKPreferencesSetSourceBufferChangeTypeEnabled(prefs, true);
}

bool WebKitHost::initialize() {
    if (m_initialized) return true;

    m_context = WKContextCreateWithConfiguration(nullptr);
    if (!m_context) return false;
    std::filesystem::path base=drive::env(L"LOCALAPPDATA");
    if(base.is_absolute()) {
        auto dir=base/L"SafariTwo"/L"WebsiteData";
        std::error_code ec;
        std::filesystem::create_directories(dir,ec);
        if(!ec){
            auto cfg=WKWebsiteDataStoreConfigurationCreate();
            auto path=[&](const wchar_t* leaf,auto setter){
                auto key=WKStringCreateWithUTF8CString(toUtf8((dir/leaf).wstring()).c_str());
                setter(cfg,key);
                WKRelease(key);
            };
            path(L"Storage",WKWebsiteDataStoreConfigurationSetGeneralStorageDirectory);
            path(L"Cache",WKWebsiteDataStoreConfigurationSetNetworkCacheDirectory);
            path(L"IndexedDB",WKWebsiteDataStoreConfigurationSetIndexedDBDatabaseDirectory);
            path(L"LocalStorage",WKWebsiteDataStoreConfigurationSetLocalStorageDirectory);
            path(L"CacheStorage",WKWebsiteDataStoreConfigurationSetCacheStorageDirectory);
            path(L"ServiceWorkers",WKWebsiteDataStoreConfigurationSetServiceWorkerRegistrationDirectory);
            path(L"Cookies.db",WKWebsiteDataStoreConfigurationSetCookieStorageFile);
            m_store=WKWebsiteDataStoreCreateWithConfiguration(cfg);
            WKRelease(cfg);
        }
    }
    if (!m_store) m_store=WKWebsiteDataStoreCreateNonPersistentDataStore();
    if (!m_store) {shutdown();return false;}
    if (!exchange::folder().empty() || !drive::Config::load().root.empty()) {
        WKContextHistoryClientV0 history{};
        history.populateVisitedLinks = [](WKContextRef ctx, const void*) {
            exchange::read([ctx](long long, const std::string& url) {
                WKStringRef link = WKStringCreateWithUTF8CString(url.c_str());
                if (link) {
                    WKContextAddVisitedLink(ctx,link);
                    WKRelease(link);
                }
            });
        };
        WKContextSetHistoryClient(m_context,&history.base);
    }

    m_initialized = true;
    return true;
}

void WebKitHost::shutdown() {
    if(m_store){WKRelease(m_store);m_store=nullptr;}
    if (m_context) {
        WKRelease(m_context);
        m_context = nullptr;
    }
    m_initialized = false;
}

WebView::WebView() = default;

WebView::~WebView() {
    destroy();
}

bool WebView::create(HWND parent, const RECT& bounds,WKPageConfigurationRef supplied) {
    frame=bounds;
    m_parent = parent;
    WebKitHost& host = WebKitHost::instance();
    if (!host.initialize()) return false;

    auto pageConfig=supplied?supplied:WKPageConfigurationCreate();
    if(!pageConfig)return false;
    if(!supplied){
        WKPageConfigurationSetContext(pageConfig,host.context());
        WKPageConfigurationSetWebsiteDataStore(pageConfig,host.dataStore());
        auto prefs=WKPreferencesCreate();
        if (!prefs) {WKRelease(pageConfig);return false;}
        configurePreferences(prefs);
        WKPageConfigurationSetPreferences(pageConfig,prefs);
        WKRelease(prefs);
    }
    m_view=WKViewCreate(bounds,pageConfig,parent);
    if(!supplied) WKRelease(pageConfig);

    if (!m_view) return false;

    // Notify WebKit that the view is hosted in an active native window so WebCore initializes media data loading
    WKViewSetIsInWindow(m_view, true);
    WKViewWindowAncestryDidChange(m_view);

    m_page = WKViewGetPage(m_view);

    if (!m_page) { destroy(); return false; }

    if (drive::env(L"SAFARI2_SILENT_TEST")==L"1") WKPageSetMuted(m_page,kWKMediaAudioMuted);
    WKPageSetAddsVisitedLinks(m_page,true);
    setupNavigationClient();
    WKPageUIClientV13 ui{};
    ui.base.version=13;
    ui.base.clientInfo=this;
    ui.mouseDidMoveOverElement=[](WKPageRef,WKHitTestResultRef hit,WKEventModifiers,WKTypeRef,const void* info) {
        auto view=static_cast<const WebView*>(info);
        if (!view->onLinkHovered) return;
        auto link=hit?WKHitTestResultCopyAbsoluteLinkURL(hit):nullptr;
        auto text=link?WKURLCopyString(link):nullptr;
        std::wstring url;
        if (text && WKStringGetLength(text)<=8192) url=wkStringToWString(text);
        if (text) WKRelease(text);
        if (link) WKRelease(link);
        view->onLinkHovered(url);
    };
    ui.runOpenPanel=[](WKPageRef,WKFrameRef,WKOpenPanelParametersRef params,
                       WKOpenPanelResultListenerRef listener,const void* info){
        const auto* view=static_cast<const WebView*>(info);
        if(view->media){WKOpenPanelResultListenerCancel(listener);return;}
        HWND owner=GetAncestor(view->window(),GA_ROOT);
        IFileOpenDialog* dialog=nullptr;
        if (drive::env(L"SAFARI2_SILENT_TEST")==L"1" || !owner || !IsWindowVisible(view->window()) || WKOpenPanelParametersGetAllowsDirectories(params) ||
            FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))) {
            WKOpenPanelResultListenerCancel(listener);
            return;
        }
        DWORD flags=FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT|FOS_NOCHANGEDIR;
        if (WKOpenPanelParametersGetAllowsMultipleFiles(params)) flags|=FOS_ALLOWMULTISELECT;
        dialog->SetTitle(L"Choose files to upload");
        IShellItemArray* items=nullptr;
        DWORD count=0;
        std::vector<WKTypeRef> urls;
        if (SUCCEEDED(dialog->SetOptions(flags)) && SUCCEEDED(dialog->Show(owner)) &&
            SUCCEEDED(dialog->GetResults(&items)) && SUCCEEDED(items->GetCount(&count))) {
            for (DWORD i=0;i<count;++i) {
                IShellItem* item=nullptr;
                if (FAILED(items->GetItemAt(i,&item))) break;
                PWSTR url=nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_URL,&url))) {
                    if (wcsncmp(url,L"file://",7)==0)
                        if (auto ref=WKURLCreateWithUTF8CString(toUtf8(url).c_str())) urls.push_back(ref);
                    CoTaskMemFree(url);
                }
                item->Release();
            }
        }
        if (items) items->Release();
        dialog->Release();
        if (urls.empty() || urls.size()!=count) WKOpenPanelResultListenerCancel(listener);
        else {
            auto files=WKArrayCreate(urls.data(),urls.size());
            auto types=WKOpenPanelParametersCopyAllowedMIMETypes(params);
            WKOpenPanelResultListenerChooseFiles(listener,files,types);
            if (types) WKRelease(types);
            WKRelease(files);
        }
        for (auto url:urls) WKRelease(url);
    };
    ui.createNewPage=[](WKPageRef,WKPageConfigurationRef cfg,WKNavigationActionRef action,WKWindowFeaturesRef,const void* info)->WKPageRef{
        auto self=static_cast<const WebView*>(info);
        if (!action || !WKNavigationActionHasUnconsumedUserGesture(action) || !self->onNewPage) return nullptr;
        auto page=self->onNewPage(cfg);
        if (page) WKRetain(page);
        return page;
    };
    WKPageSetPageUIClient(m_page,&ui.base);

    return true;
}

bool WebView::openMedia(const std::wstring& target){
    if(!videoSite(target))return false;
    mediaForward.clear();
    if(media && media->web){
        media->address=target;
        media->web->Navigate(target.c_str());
        return true;
    }
    if(media)leaveMedia();
    auto tab=std::make_shared<MediaTab>(this);
    tab->zoom=pageZoom();
    if(!tab->start(m_parent,frame,target,shown))return false;
    media=tab;
    WKPageSetMuted(m_page,kWKMediaAudioMuted);
    WKViewSetIsInWindow(m_view,false);
    ShowWindow(WKViewGetWindow(m_view),SW_HIDE);
    if(onUrlChanged)onUrlChanged(target);
    if(onTitleChanged)onTitleChanged(L"YouTube");
    tab->loading(true);
    return true;
}
void WebView::leaveMedia(){
    if(!media)return;
    media->close();media.reset();
    if(drive::env(L"SAFARI2_SILENT_TEST")!=L"1")WKPageSetMuted(m_page,0);
    setVisible(shown);
    if(shown)setBounds(frame);
    if(onLoadingChanged)onLoadingChanged(false);
}
void WebView::destroy() {
    if(media){media->view=nullptr;media->close();media.reset();}
    if (m_view) {
        HWND w = WKViewGetWindow(m_view);
        if (w) ShowWindow(w, SW_HIDE);
        WKViewSetIsInWindow(m_view, false);
        if (m_page && !WKPageIsClosed(m_page)) {
            WKPageSetPageStateClient(m_page,nullptr);
            WKPageSetPageNavigationClient(m_page,nullptr);
            WKPageSetPageUIClient(m_page,nullptr);
        }
        // The WinCairo child window holds a raw view pointer. WM_DESTROY closes the page.
        if (w && IsWindow(w)) DestroyWindow(w);
        else if (m_page && !WKPageIsClosed(m_page)) WKPageClose(m_page);
        WKRelease(m_view);
        m_view = nullptr;
        m_page = nullptr;
    }
}

HWND WebView::window() const {
    if(media)return media->host;
    return m_view ? WKViewGetWindow(m_view) : nullptr;
}

void WebView::setBounds(const RECT& bounds) {
    frame=bounds;if(media){media->resize(bounds);return;}
    HWND w = window();
    if (w) {
        SetWindowPos(w, HWND_TOP,
            bounds.left, bounds.top,
            bounds.right - bounds.left, bounds.bottom - bounds.top,
            SWP_NOACTIVATE | SWP_SHOWWINDOW);
        RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        if (m_view) {
            WKViewWindowAncestryDidChange(m_view);
        }
    }
}

void WebView::setVisible(bool visible) {
    shown=visible;if(media){media->show(visible);return;}
    if (m_view) {
        WKViewSetIsInWindow(m_view, visible);
        if (visible) {
            WKViewWindowAncestryDidChange(m_view);
        }
    }
    HWND w = window();
    if (w) {
        if (visible) {
            ShowWindow(w, SW_SHOW);
            SetWindowPos(w, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            InvalidateRect(w, nullptr, TRUE);
            UpdateWindow(w);
            RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN | RDW_ERASE);
        } else {
            ShowWindow(w, SW_HIDE);
        }
    }
}

void WebView::setFocus() {
    if(media){if(media->controller)media->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);return;}
    HWND w = window();
    if (w) {
        SetFocus(w);
        if (m_view) {
            WKViewWindowAncestryDidChange(m_view);
        }
    }
}

void WebView::loadUrl(const std::wstring& targetUrl) {
    mediaForward.clear();
    m_failedUrl.clear();
    if (!m_page) return;


    if(openMedia(targetUrl))return;
    leaveMedia();
    std::string utf8 = toUtf8(targetUrl);
    WKURLRef urlRef = WKURLCreateWithUTF8CString(utf8.c_str());
    WKPageLoadURL(m_page, urlRef);
    WKRelease(urlRef);
}

void WebView::loadHtml(const std::string& html, const std::string& baseUrl) {
    mediaForward.clear();
    leaveMedia();
    if (!m_page) return;
    WKStringRef htmlRef = WKStringCreateWithUTF8CString(html.c_str());
    WKURLRef baseRef = WKURLCreateWithUTF8CString(baseUrl.c_str());
    WKPageLoadHTMLString(m_page, htmlRef, baseRef);
    WKRelease(htmlRef);
    WKRelease(baseRef);
}

void WebView::goBack() {
    if(media){
        if(!canGoBack())return;
        BOOL back=FALSE;
        if(media->web)media->web->get_CanGoBack(&back);
        if(back)media->web->GoBack();
        else{
            auto forward=media->address;
            leaveMedia();
            if(onUrlChanged)onUrlChanged(url());
            if(onTitleChanged)onTitleChanged(title());
            mediaForward=forward;
            if(onNavStateChanged)onNavStateChanged();
        }
        return;
    }
    if (m_page && canGoBack()) WKPageGoBack(m_page);
}

void WebView::goForward() {
    if(media){if(media->web)media->web->GoForward();return;}
    if(!mediaForward.empty()){auto next=mediaForward;loadUrl(next);return;}
    if (m_page && canGoForward()) WKPageGoForward(m_page);
}

void WebView::reload() {
    if(media){if(media->web)media->web->Reload();else{auto retry=media->address;leaveMedia();loadUrl(retry);}return;}
    if(!m_failedUrl.empty()){auto retry=m_failedUrl;m_failedUrl.clear();loadUrl(retry);return;}
    if (m_page) WKPageReload(m_page);
}

void WebView::stop() {
    if(media){if(media->web)media->web->Stop();return;}
    if (m_page) WKPageStopLoading(m_page);
}

bool WebView::canGoBack() const {
    if(media){
        BOOL back=FALSE;
        if(media->web)media->web->get_CanGoBack(&back);
        if(back)return true;
        auto previous=WKPageCopyActiveURL(m_page);
        if(!previous)return false;
        WKRelease(previous);
        return true;
    }
    return m_page ? WKPageCanGoBack(m_page) : false;
}

bool WebView::canGoForward() const {
    if(media){BOOL f=FALSE;if(media->web)media->web->get_CanGoForward(&f);return f;}
    if(!mediaForward.empty())return true;
    return m_page ? WKPageCanGoForward(m_page) : false;
}

double WebView::estimatedProgress() const {
    if(media)return media->busy?0.45:1.0;
    return m_page ? WKPageGetEstimatedProgress(m_page) : 0.0;
}

void WebView::setPageZoom(double factor) {
    if(media){media->zoom=factor;if(media->controller)media->controller->put_ZoomFactor(factor);}
    if (m_page) {
        WKPageSetPageZoomFactor(m_page, factor);
    }
}

double WebView::pageZoom() const {
    if(media)return media->zoom;
    return m_page ? WKPageGetPageZoomFactor(m_page) : 1.0;
}

std::wstring WebView::title() const {
    if (!m_page) return {};
    WKStringRef titleRef = WKPageCopyTitle(m_page);
    if (!titleRef) return {};
    std::wstring result = wkStringToWString(titleRef);
    WKRelease(titleRef);
    return result;
}

std::wstring WebView::url() const {
    if(media)return media->address;
    if (!m_page) return {};
    WKURLRef urlRef = WKPageCopyActiveURL(m_page);
    if (!urlRef) {
        urlRef = WKPageCopyProvisionalURL(m_page);
    }
    if (!urlRef) return {};
    WKStringRef strRef = WKURLCopyString(urlRef);
    std::wstring result = wkStringToWString(strRef);
    if (strRef) WKRelease(strRef);
    WKRelease(urlRef);
    return result;
}

void WebView::find(const std::wstring& text,bool backwards) {
    if(media)return;
    if (!m_page) return;
    if (text.empty()) { WKPageHideFindUI(m_page); return; }
    auto needle=WKStringCreateWithUTF8CString(toUtf8(text).c_str());
    WKPageFindString(m_page,needle,kWKFindOptionsCaseInsensitive|kWKFindOptionsWrapAround|
        kWKFindOptionsShowFindIndicator|kWKFindOptionsShowHighlight|(backwards?kWKFindOptionsBackwards:0),1000);
    WKRelease(needle);
}

static std::map<WKDownloadRef,uint64_t> transfers;
static uint64_t nextTransfer=1;
static void attachDownload(WKDownloadRef download) {
    if (!download || transfers.contains(download)) return;
    WKDownloadClientV0 client{};
    client.decideDestinationWithResponse=[](WKDownloadRef d,WKURLResponseRef response,WKStringRef suggestion,const void*) -> WKStringRef {
        if (drive::env(L"SAFARI2_SILENT_TEST")==L"1") return nullptr;
        auto name=wkStringToWString(suggestion);
        name.erase(0,name.find_last_of(L"\\/")+1);
        for (auto& ch:name) if (ch<32 || wcschr(L":*?\"<>|",ch)) ch=L'_';
        if (name.empty() || name==L"." || name==L"..") name=L"download.bin";
        wchar_t path[32768]{};
        wcsncpy_s(path,name.c_str(),_TRUNCATE);
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner=GetActiveWindow();
        dialog.lpstrTitle=L"Save download";
        dialog.lpstrFilter=L"All files\0*.*\0\0";
        dialog.lpstrFile=path;
        dialog.nMaxFile=32768;
        dialog.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_OVERWRITEPROMPT|OFN_EXPLORER;
        if (!GetSaveFileNameW(&dialog)) return nullptr;
        auto url=response?WKURLResponseCopyURL(response):nullptr;
        auto text=url?WKURLCopyString(url):nullptr;
        auto source=wkStringToWString(text);
        if (text) WKRelease(text);
        if (url) WKRelease(url);
        auto id=nextTransfer++;
        transfers[d]=id;
        auto& manager=DownloadsManager::instance();
        manager.addDownload(id,std::filesystem::path(path).filename().wstring(),path,source,
            response?WKURLResponseGetExpectedContentLength(response):0);
        return WKStringCreateWithUTF8CString(toUtf8(path).c_str());
    };
    client.didWriteData=[](WKDownloadRef d,long long bytes,long long,long long total,const void*){
        if (auto i=transfers.find(d); i!=transfers.end()) DownloadsManager::instance().updateProgress(i->second,bytes,total);
    };
    client.didFinish=[](WKDownloadRef d,const void*){
        if(auto entry=transfers.extract(d); !entry.empty()) DownloadsManager::instance().markCompleted(entry.mapped());
    };
    client.didFailWithError=[](WKDownloadRef d,WKErrorRef,WKDataRef,const void*){
        if(auto entry=transfers.extract(d); !entry.empty()) DownloadsManager::instance().markFailed(entry.mapped());
    };
    WKDownloadSetClient(download,&client.base);
}

void WebView::cancelDownload(uint64_t id) {
    for (auto it=transfers.begin();it!=transfers.end();++it) {
        if (it->second!=id) continue;
        auto download=it->first;
        transfers.erase(it);
        WKDownloadCancel(download,nullptr,[](WKDataRef,const void*){});
        DownloadsManager::instance().cancelDownload(id);
        return;
    }
}

void WebView::setupNavigationClient() {
    if (!m_page) return;
    WKPageStateClientV0 state{};
    state.base.clientInfo=this;
    state.didChangeTitle=[](const void* info) {
        auto* view=static_cast<const WebView*>(info);
        if(view->media)return;
        if (view->onTitleChanged) view->onTitleChanged(view->title());
    };
    WKPageSetPageStateClient(m_page,&state.base);

    WKPageNavigationClientV3 client{};
    client.base.version = 3;
    client.base.clientInfo = this;
    client.didStartProvisionalNavigation = didStartProvisionalNavigation;
    client.didCommitNavigation = didCommitNavigation;
    client.didFinishNavigation = didFinishNavigation;
    client.didSameDocumentNavigation=[](WKPageRef, WKNavigationRef, WKSameDocumentNavigationType type, WKTypeRef, const void* info) {
        auto* view=static_cast<const WebView*>(info);
        if(view->media)return;
        const auto current=view->url();
        if (!isWebUrl(current)) return;
        if (view->onUrlChanged) view->onUrlChanged(current);
        if (view->onNavStateChanged) view->onNavStateChanged();
        // A new history entry represents a visit. Replacing state or scrolling
        // to an anchor should not repeatedly append to a device feed.
        if (type==kWKSameDocumentNavigationSessionStatePush && view->onVisitFinished)
            view->onVisitFinished(current);
    };
    client.didFailNavigation = didFailNavigation;
    client.didFailProvisionalNavigation = didFailNavigation;
    client.decidePolicyForNavigationAction=[](WKPageRef,WKNavigationActionRef action,WKFramePolicyListenerRef listener,WKTypeRef,const void* info){
        auto self=static_cast<WebView*>(const_cast<void*>(info));
        auto req=WKNavigationActionCopyRequest(action);
        auto url=req?WKURLRequestCopyURL(req):nullptr;
        auto str=url?WKURLCopyString(url):nullptr;
        auto target=wkStringToWString(str);
        if(str) WKRelease(str);
        if(url) WKRelease(url);
        if(req) WKRelease(req);
        if(videoSite(target) && !self->media){
            auto frame=WKNavigationActionCopyTargetFrameInfo(action);
            bool main=frame && WKFrameInfoGetIsMainFrame(frame);
            if(frame)WKRelease(frame);
            if(main && self->openMedia(target)){WKFramePolicyListenerIgnore(listener);return;}
        }
        if(target.starts_with(L"chronos:") || target.starts_with(L"safari:")){
            auto command=target.substr(target.find(L':')+1);
            if(command!=L"error" && command!=L"start" && command!=L"downloads" && !command.starts_with(L"settings")){
                auto current=self->url();
                WKFramePolicyListenerIgnore(listener);
                if (current.starts_with(L"chronos:") || current.starts_with(L"safari:")){
                    if (command==L"retry")self->reload();
                    else if(self->onUrlChanged) self->onUrlChanged(target);
                }
                return;
            }
        }
        if (WKNavigationActionShouldPerformDownload(action)) WKFramePolicyListenerDownload(listener);
        else WKFramePolicyListenerUse(listener);
    };
    client.decidePolicyForNavigationResponse=[](WKPageRef,WKNavigationResponseRef nav,WKFramePolicyListenerRef listener,WKTypeRef,const void*){
        auto response=WKNavigationResponseCopyResponse(nav);
        bool attachment=response && WKURLResponseIsAttachment(response);
        if (response) WKRelease(response);
        if (attachment || !WKNavigationResponseCanShowMIMEType(nav)) WKFramePolicyListenerDownload(listener);
        else WKFramePolicyListenerUse(listener);
    };
    client.navigationActionDidBecomeDownload=[](WKPageRef,WKNavigationActionRef,WKDownloadRef d,const void*){attachDownload(d);};
    client.navigationResponseDidBecomeDownload=[](WKPageRef,WKNavigationResponseRef,WKDownloadRef d,const void*){attachDownload(d);};
    client.contextMenuDidCreateDownload=[](WKPageRef,WKDownloadRef d,const void*){attachDownload(d);};
    WKPageSetPageNavigationClient(m_page, &client.base);
}

void WebView::didStartProvisionalNavigation(WKPageRef page, WKNavigationRef, WKTypeRef, const void* clientInfo) {
    auto* self = static_cast<WebView*>(const_cast<void*>(clientInfo));
    if(self->media)return;
    self->mediaForward.clear();
    self->m_isLoading = true;
    if (self->onLoadingChanged) self->onLoadingChanged(true);

    if (self->onNavStateChanged) self->onNavStateChanged();
}

void WebView::didCommitNavigation(WKPageRef, WKNavigationRef, WKTypeRef, const void* clientInfo) {
    auto* self = static_cast<WebView*>(const_cast<void*>(clientInfo));
    if(self->media)return;
    if (self->onUrlChanged) self->onUrlChanged(self->url());
    if (self->onTitleChanged) self->onTitleChanged(self->title());
    if (self->onNavStateChanged) self->onNavStateChanged();
}

void WebView::didFinishNavigation(WKPageRef, WKNavigationRef, WKTypeRef, const void* clientInfo) {
    auto* self = static_cast<WebView*>(const_cast<void*>(clientInfo));
    if(self->media)return;
    self->m_isLoading = false;
    if (self->onLoadingChanged) self->onLoadingChanged(false);
    if (self->onTitleChanged) self->onTitleChanged(self->title());
    const auto completed=self->url();
    if(isWebUrl(completed))self->m_failedUrl.clear();
    if (self->onVisitFinished) self->onVisitFinished(completed);
    if (self->onUrlChanged) self->onUrlChanged(completed);
    if (self->onNavStateChanged) self->onNavStateChanged();
}

void WebView::didFailNavigation(WKPageRef, WKNavigationRef, WKErrorRef error, WKTypeRef, const void* clientInfo) {
    auto* self = static_cast<WebView*>(const_cast<void*>(clientInfo));
    if(self->media)return;
    self->m_isLoading = false;
    if (self->onLoadingChanged) self->onLoadingChanged(false);
    if (self->onNavStateChanged) self->onNavStateChanged();

    if (error && drive::env(L"SAFARI2_SILENT_TEST")==L"1")
        SetPropW(self->m_parent,L"S2TestError",reinterpret_cast<HANDLE>(static_cast<INT_PTR>(WKErrorGetErrorCode(error))));
    if(!error || WKErrorGetErrorCode(error)==kWKErrorCodeFrameLoadInterruptedByPolicyChange || WKErrorGetErrorCode(error)==-999) return;
    auto failing=WKErrorCopyFailingURL(error);
    auto str=failing?WKURLCopyString(failing):nullptr;
    auto curUrl=wkStringToWString(str);
    if(str)WKRelease(str);
    if(failing)WKRelease(failing);
    if(isWebUrl(curUrl)) {
        self->m_failedUrl=curUrl;
        std::string errHtml =
            "<!DOCTYPE html><html><head><meta charset='utf-8'>"
            "<style>"
            "body{background:#1c1c1e;color:#f5f5f7;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI Variable Text',sans-serif;"
            "display:flex;flex-direction:column;align-items:center;justify-content:center;min-height:85vh;margin:0;user-select:none;}"
            ".icon{font-size:44px;margin-bottom:18px;opacity:0.7;}"
            "h1{font-size:22px;font-weight:600;margin:0 0 10px;}"
            "p{font-size:14px;color:#8e8e93;max-width:440px;text-align:center;line-height:1.5;margin:0 0 24px;}"
            ".btn{background:#007aff;color:#fff;padding:8px 22px;border-radius:8px;font-size:14px;text-decoration:none;font-weight:500;}"
            "</style></head><body>"
            "<div class='icon'>⚠️</div>"
            "<h1>Safari Can't Open the Page</h1>"
            "<p>The page could not be opened because the server stopped responding or the network connection was interrupted.</p>"
            "<a class='btn' href='chronos:retry'>Try Again</a>"
            "</body></html>";
        self->loadHtml(errHtml, "chronos:error");
    }
}

} // namespace safari
