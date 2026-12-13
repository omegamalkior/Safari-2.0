#pragma once
#include "../third_party/WebView2/WebView2.h"
#include <wrl/client.h>
#include <atomic>
#include <shlwapi.h>
#include "visit_key.h"

namespace safari {
using Microsoft::WRL::ComPtr;
template<class T> inline const wchar_t* callbackIID=nullptr;
#include "media_iids.h"
template<class Sig,class F> struct Event;
template<class T,class A,class B,class F>
struct Event<HRESULT(STDMETHODCALLTYPE T::*)(A,B),F> final:T {
    std::atomic<ULONG> refs{1};
    F f;
    explicit Event(F fn):f(std::move(fn)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** ptr) override {
        if(!ptr)return E_POINTER;
        *ptr=nullptr;
        IID iid{};
        IIDFromString(callbackIID<T>,&iid);
        if(id!=IID_IUnknown && id!=iid)return E_NOINTERFACE;
        *ptr=static_cast<T*>(this);AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return ++refs;}
    ULONG STDMETHODCALLTYPE Release() override {auto count=--refs;if(!count)delete this;return count;}
    HRESULT STDMETHODCALLTYPE Invoke(A a,B b) override {
        try{f(a,b);return S_OK;}catch(...){return E_FAIL;}
    }
};
template<class T,class F> auto handler(F fn) {
    ComPtr<T> h;
    h.Attach(new Event<decltype(&T::Invoke),F>(std::move(fn)));
    return h;
}

inline bool videoSite(const std::wstring& url) {
    auto u=visitedKey(url);
    if(!u.starts_with(L"https://") && !u.starts_with(L"http://"))return false;
    auto i=u.find(L"://")+3;
    auto host=u.substr(i,u.find(L'/',i)-i);
    return host==L"youtube.com"||host==L"www.youtube.com"||host==L"m.youtube.com"||
        host==L"youtu.be"||host==L"music.youtube.com";
}
struct MediaTab:std::enable_shared_from_this<MediaTab> {
    WebView* view;
    HWND host{};
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    std::wstring address,last;
    bool visible=true,busy=true,fullscreen=false,videoTest=false,preview=false;
    double zoom=1;
    explicit MediaTab(WebView* v):view(v){}
    ~MediaTab(){close();}
    void close(){
        if(fullscreen && view && view->onMediaFullscreen)view->onMediaFullscreen(false);
        view=nullptr;
        if(controller)controller->Close();
        web.Reset();controller.Reset();
        if(host && IsWindow(host))DestroyWindow(host);
        host=nullptr;
    }
    void resize(RECT r) {
        int w=std::max(1L,r.right-r.left),h=std::max(1L,r.bottom-r.top);
        SetWindowPos(host,HWND_TOP,r.left,r.top,w,h,SWP_NOACTIVATE);
        if(controller)controller->put_Bounds({0,0,w,h});
    }
    void show(bool enabled) {
        visible=enabled;
        ShowWindow(host,enabled?SW_SHOWNOACTIVATE:SW_HIDE);
        if(controller)controller->put_IsVisible(enabled);
    }
    void loading(bool value){
        busy=value;
        if(view && view->onLoadingChanged)view->onLoadingChanged(value);
    }
    void failed(){
        loading(false);
        if(view && view->onTitleChanged)view->onTitleChanged(L"Video engine unavailable. Reload to retry");
    }
    void title(){
        LPWSTR raw=nullptr;
        if(web && SUCCEEDED(web->get_DocumentTitle(&raw)) && raw){
            std::wstring text(raw);CoTaskMemFree(raw);
            if(view && view->onTitleChanged)view->onTitleChanged(text);
        }
    }
    void notify(bool completed){
        LPWSTR raw=nullptr;
        if(!web || FAILED(web->get_Source(&raw)) || !raw)return;
        std::wstring url(raw);CoTaskMemFree(raw);
        if(!isWebUrl(url))return;
        address=url;
        if(view && view->onUrlChanged)view->onUrlChanged(url);
        if(completed && view && view->onVisitFinished && last!=url){
            last=url;view->onVisitFinished(url);
        }
    }
    void ready(ICoreWebView2Controller* c) {
        controller=c;
        if(FAILED(c->get_CoreWebView2(&web)) || !web){failed();return;}
        RECT client{};GetClientRect(host,&client);
        c->put_Bounds(client);c->put_ZoomFactor(zoom);c->put_IsVisible(visible);
        const bool silent=drive::env(L"SAFARI2_SILENT_TEST")==L"1";
        if(silent){
            IID iid{};IIDFromString(L"{E9632730-6E1E-43AB-B7B8-7B2C9E62E094}",&iid);
            ComPtr<ICoreWebView2_8> audio;
            if(FAILED(web->QueryInterface(iid,reinterpret_cast<void**>(audio.GetAddressOf())))||FAILED(audio->put_IsMuted(TRUE))){failed();return;}
        }
        auto weak=weak_from_this();
        EventRegistrationToken token{};
        videoTest=silent && drive::env(L"SAFARI2_VIDEO_TEST")==L"1";
        c->add_AcceleratorKeyPressed(handler<ICoreWebView2AcceleratorKeyPressedEventHandler>([weak](auto,auto args){
            COREWEBVIEW2_KEY_EVENT_KIND kind{};
            args->get_KeyEventKind(&kind);
            if(kind!=COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN && kind!=COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN)return;
            UINT key=0;args->get_VirtualKey(&key);
            auto s=weak.lock();
            if(!s || !s->visible || !s->host)return;
            bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
            bool alt=(GetKeyState(VK_MENU)&0x8000)!=0;
            if((ctrl && (std::wstring_view(L"LTWBDHJMR").find((wchar_t)key)!=std::wstring_view::npos || key==VK_TAB || key==VK_OEM_COMMA)) ||
               (alt && (key==VK_LEFT || key==VK_RIGHT)) || key==VK_F11){
                args->put_Handled(TRUE);
                PostMessageW(GetParent(s->host),WM_KEYDOWN,key,1);
            }
        }).Get(),&token);
        web->add_ContainsFullScreenElementChanged(handler<ICoreWebView2ContainsFullScreenElementChangedEventHandler>([weak](auto w,auto){
            if(auto s=weak.lock();s && s->view){
                BOOL enabled=FALSE;w->get_ContainsFullScreenElement(&enabled);
                s->fullscreen=enabled;
                if(s->view->onMediaFullscreen)s->view->onMediaFullscreen(enabled);
            }
        }).Get(),&token);
        web->add_DocumentTitleChanged(handler<ICoreWebView2DocumentTitleChangedEventHandler>([weak](auto,auto){
            if(auto s=weak.lock()){
                s->title();
                if(s->videoTest && !s->preview && videoSite(s->address)){
                    LPWSTR title=nullptr;s->web->get_DocumentTitle(&title);
                    bool play=title && std::wstring_view(title).starts_with(L"Video test 4|") && !std::wstring_view(title).starts_with(L"Video test 4|0.");
                    CoTaskMemFree(title);
                    if(play){
                        auto dir=std::filesystem::path(drive::env(L"TEMP"));
                        ComPtr<IStream> stream;
                        if(dir.is_absolute() && SUCCEEDED(SHCreateStreamOnFileEx((dir/L"frame.png").c_str(),STGM_WRITE|STGM_SHARE_EXCLUSIVE|STGM_FAILIFTHERE,FILE_ATTRIBUTE_NORMAL,TRUE,nullptr,&stream))){
                            s->preview=SUCCEEDED(s->web->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,stream.Get(),nullptr));
                        }
                    }
                }
            }
        }).Get(),&token);
        web->add_NavigationStarting(handler<ICoreWebView2NavigationStartingEventHandler>([weak](auto,auto args){
            LPWSTR raw=nullptr;args->get_Uri(&raw);std::wstring url=raw?raw:L"";CoTaskMemFree(raw);
            if(!isWebUrl(url)){args->put_Cancel(TRUE);return;}
            if(auto s=weak.lock())s->loading(true);
        }).Get(),&token);
        web->add_SourceChanged(handler<ICoreWebView2SourceChangedEventHandler>([weak](auto,auto args){
            BOOL doc=TRUE;args->get_IsNewDocument(&doc);
            if(auto s=weak.lock())s->notify(!doc&&!s->busy);
        }).Get(),&token);
        web->add_NavigationCompleted(handler<ICoreWebView2NavigationCompletedEventHandler>([weak,silent](auto w,auto args){
            if(auto s=weak.lock()){
                BOOL ok=FALSE;args->get_IsSuccess(&ok);
                s->loading(false);s->title();s->notify(ok);
                if(ok && silent && s->videoTest && videoSite(s->address)){
                    w->ExecuteScript(LR"JS((()=>{
                    if(window.__s2probe)return;window.__s2probe=true;let n=0;const id=setInterval(()=>{
                    let v=document.querySelector('video');if(++n>10)clearInterval(id);
                    if(v){v.muted=true;if(v.paused&&n<=3)v.play().catch(()=>{});
                    document.title='Video test '+[v.readyState,v.currentTime.toFixed(2),v.videoWidth,v.videoHeight,v.getVideoPlaybackQuality().totalVideoFrames,v.error?.code,document.querySelector('.ytp-error')?.innerText?.slice(0,50)].join('|');}
                    },1500)})())JS",nullptr);
                }
            }
        }).Get(),&token);
        web->add_HistoryChanged(handler<ICoreWebView2HistoryChangedEventHandler>([weak](auto,auto){
            if(auto s=weak.lock();s && s->view && s->view->onNavStateChanged)s->view->onNavStateChanged();
        }).Get(),&token);
        web->add_NewWindowRequested(handler<ICoreWebView2NewWindowRequestedEventHandler>([](auto w,auto args){
            args->put_Handled(TRUE);
            LPWSTR raw=nullptr;BOOL user=FALSE;args->get_IsUserInitiated(&user);
            args->get_Uri(&raw);if(user && raw && isWebUrl(raw))w->Navigate(raw);CoTaskMemFree(raw);
        }).Get(),&token);
        web->add_PermissionRequested(handler<ICoreWebView2PermissionRequestedEventHandler>([](auto,auto args){
            args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
        }).Get(),&token);
        if(FAILED(web->Navigate(address.c_str())))failed();
        else if(visible && GetFocus()==GetParent(host))c->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    }
    bool start(HWND parent,RECT bounds,const std::wstring& url,bool active){
        wchar_t path[32768]{};
        if(!GetModuleFileNameW(nullptr,path,32768))return false;
        static HMODULE loader=LoadLibraryExW((std::filesystem::path(path).parent_path()/L"WebView2Loader.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!loader)return false;
        auto create=reinterpret_cast<decltype(&CreateCoreWebView2EnvironmentWithOptions)>(GetProcAddress(loader,"CreateCoreWebView2EnvironmentWithOptions"));
        std::filesystem::path folder=drive::env(L"LOCALAPPDATA");
        if(!create || !folder.is_absolute())return false;
        folder/=L"SafariTwo/MediaProfile";
        host=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,0,0,1,1,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!host)return false;
        resize(bounds);show(active);address=url;
        auto weak=weak_from_this();
        auto callback=handler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([weak](HRESULT hr,auto env){
            auto s=weak.lock();if(!s || !s->view)return;
            if(FAILED(hr)||!env){s->failed();return;}
            auto callback=handler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([weak](HRESULT hr,auto c){
                if(auto s=weak.lock();s && s->view){
                    if(SUCCEEDED(hr)&&c)s->ready(c);else s->failed();
                }else if(c)c->Close();
            });
            if(FAILED(env->CreateCoreWebView2Controller(s->host,callback.Get())))s->failed();
        });
        return SUCCEEDED(create(nullptr,folder.c_str(),nullptr,callback.Get()));
    }
};
}
