#pragma once
#include "settings_page.h"
#include "history_exchange.h"
#include <sstream>
#include <iomanip>
#include <filesystem>
#include <fstream>
#include <vector>

namespace safari::prefs {
namespace fs=std::filesystem;
inline fs::path location() {
    wchar_t path[32768]{};
    auto n=GetEnvironmentVariableW(L"LOCALAPPDATA",path,32768);
    if (n==0 || n>=32768 || !fs::path(path).is_absolute()) return {};
    return fs::path(path)/L"SafariTwo"/L"Preferences.txt";
}
struct Library {
    BrowserSettings options;
    std::wstring mode=L"System";
    using List=std::vector<std::pair<std::wstring,std::wstring>>;
    List bookmarks,reading;
    bool save(const fs::path& file) const {
        if (file.empty()) return false;
        std::error_code ec;
        fs::create_directories(file.parent_path(),ec);
        if(ec)return false;
        auto tmp=file;
        tmp+=L".tmp."+std::to_wstring(GetCurrentProcessId());
        std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
        if(!out)return false;
        out<<"SafariTwo 1\n"<<std::quoted(toUtf8(mode))<<' '<<std::quoted(toUtf8(options.searchEngine))<<' '
           <<std::quoted(toUtf8(options.newTabSetting))<<' '<<std::quoted(toUtf8(options.homepage))<<' '
           <<options.pageZoom<<' '<<options.showFullUrl<<'\n';
        auto add=[&](char tag,const List& list){
            for(const auto& [name,url]:list)
                if(exchange::web(toUtf8(url)))out<<tag<<' '<<std::quoted(toUtf8(name.substr(0,512)))<<' '<<std::quoted(toUtf8(url))<<'\n';
        };
        add('B',bookmarks);add('R',reading);
        out.flush();
        auto bytes=out.tellp();
        out.close();
        if(out && bytes>0 && bytes<=8*1024*1024 && MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        fs::remove(tmp,ec);return false;
    }
    bool load(const fs::path& file) {
        std::error_code ec;
        if(file.empty() || fs::file_size(file,ec)>8*1024*1024 || ec)return false;
        std::ifstream in(file,std::ios::binary);
        std::string head,m,e,n,h;
        Library next;
        if(!std::getline(in,head) || (head!="SafariTwo 1" && head!="SafariTwo 1\r") ||
            !(in>>std::quoted(m)>>std::quoted(e)>>std::quoted(n)>>std::quoted(h)>>next.options.pageZoom>>next.options.showFullUrl))return false;
        if(!std::isfinite(next.options.pageZoom)||next.options.pageZoom<0.5||next.options.pageZoom>3)return false;
        if(m=="Dark"||m=="Light")next.mode=toUtf16(m);
        next.options.searchEngine=toUtf16(e);
        if(n=="Homepage"||n=="Empty Page")next.options.newTabSetting=toUtf16(n);
        if(exchange::web(h))next.options.homepage=toUtf16(h);
        char kind;
        while(in>>kind){
            std::string name,url;
            if(!(in>>std::quoted(name)>>std::quoted(url)) || (kind!='B' && kind!='R') || !exchange::web(url))return false;
            (kind=='B'?next.bookmarks:next.reading).emplace_back(toUtf16(name),toUtf16(url));
        }
        if(!in.eof())return false;
        *this=std::move(next);
        return true;
    }
};
}
