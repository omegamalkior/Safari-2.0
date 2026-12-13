#pragma once
#include "drive.h"
#include "util.h"
namespace safari {
struct HistoryItem {
    std::wstring title;
    std::wstring url;
    std::wstring domain;
    SYSTEMTIME time;
    long long stamp = 0;
};

// Input is newest first. Sidebar truncation must never suppress visited-link callbacks.
template<class Callback>
size_t mergeVisits(std::vector<HistoryItem>& history,const drive::Rows& visits,long long cleared,Callback visit) {
    size_t shown=0;
    for (const auto& [stamp,url] : visits) {
        if (stamp<=cleared) continue;
        visit(url,stamp);
        if (shown>=200 || (history.size()>=200 && stamp<=history.back().stamp)) continue;
        HistoryItem item{};
        item.stamp=stamp;
        item.url=toUtf16(url);
        if (item.url.empty()) continue;
        auto it=std::find_if(history.begin(),history.end(),[&](const auto& h){return h.url==item.url;});
        if (it!=history.end() && it->stamp>=stamp) continue;
        item.domain=extractDomain(item.url);
        item.title=item.domain;
        ULARGE_INTEGER ticks{};
        ticks.QuadPart=116444736000000000ULL+stamp*10ULL;
        FILETIME utc{ticks.LowPart,ticks.HighPart},local{};
        if (!FileTimeToLocalFileTime(&utc,&local) || !FileTimeToSystemTime(&local,&item.time)) continue;
        if (it!=history.end()) history.erase(it);
        auto pos=std::lower_bound(history.begin(),history.end(),stamp,
            [](const auto& h,long long t){return h.stamp>t;});
        history.insert(pos,std::move(item));
        if (history.size()>200) history.pop_back();
        ++shown;
    }
    return shown;
}
}
