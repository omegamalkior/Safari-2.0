#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace safari {
// Match HTTP(S) authority spelling across feeds and Favorites. Preserve
// path case, non-root trailing slashes, queries, fragments and custom ports.
template<class String>
inline String webVisitKey(String url) {
    auto start=url.find(':');
    if ((start!=4 && start!=5) || start+3>url.size() ||
        url[start+1]!='/' || url[start+2]!='/') return url;
    start+=3;
    auto end=start;
    while(end<url.size() && url[end]!='/' && url[end]!='?' && url[end]!='#') {
        if(url[end]=='@') return url;
        ++end;
    }
    if(end==start) return url;
    const std::string_view scheme=start==7 ? "http://" : "https://";
    auto lower=[](auto c){return c>='A' && c<='Z' ? c+'a'-'A' : c;};
    for(size_t i=0;i<start;++i) if(lower(url[i])!=scheme[i]) return url;
    for(size_t i=0;i<end;++i) url[i]=lower(url[i]);
    const std::string_view port=start==7 ? ":80" : ":443";
    if(end-start>port.size() && std::equal(port.begin(),port.end(),url.begin()+(end-port.size()))) {
        end-=port.size();
        url.erase(end,port.size());
    }
    if(end==url.size() || url[end]!='/') url.insert(end,1,'/');
    return url;
}
inline std::wstring visitedKey(std::wstring url) {
    return webVisitKey(std::move(url));
}
}
