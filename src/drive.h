#pragma once
#include "history_exchange.h"
#include "visit_key.h"
#include <map>
#include <vector>
#include <algorithm>
#include <utility>

namespace safari::drive {
using Rows = std::vector<std::pair<long long,std::string>>;
using namespace std::chrono;
namespace fs = std::filesystem;
inline long long now() { return duration_cast<microseconds>(system_clock::now().time_since_epoch()).count(); }
inline std::wstring env(const wchar_t* name) {
    wchar_t value[32768]{};
    auto n=GetEnvironmentVariableW(name,value,32768);
    return n && n<32768 ? std::wstring(value,n) : L"";
}
inline bool identifier(std::wstring_view name) {
    return !name.empty() && name.size()<=64 &&
        name.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")==name.npos;
}
inline bool feed(std::wstring_view name) {
    return name.size()>7 && name.starts_with(L"s2-") && name.ends_with(L".tsv") &&
        identifier(name.substr(3,name.size()-7));
}
struct Config {
    fs::path root;
    std::wstring writer;
    static fs::path settingsFile() {
        fs::path base=env(L"LOCALAPPDATA");
        return base.is_absolute()?base/L"SafariTwo"/L"Exchange.cfg":fs::path{};
    }
    static fs::path readingSettings() {
        auto settings=settingsFile();
        return settings.empty()?fs::path{}:settings.parent_path()/L"ReadingShare.cfg";
    }
    static Config readSaved(const fs::path& path) {
        std::error_code ec;
        if(path.empty() || fs::file_size(path,ec)>65536 || ec) return {};
        std::ifstream file(path,std::ios::binary);
        std::string dir,writer;
        if(!std::getline(file,dir)||!std::getline(file,writer))return {};
        if (dir=="@automatic" && writer.empty() && path==settingsFile())
            return {path.parent_path()/L"AppleHistory"/L"Visits", {}};
        try {
            Config c{fs::path(std::u8string(reinterpret_cast<const char8_t*>(dir.data()),dir.size())),std::wstring(writer.begin(),writer.end())};
            if(!c.root.is_absolute() || (!writer.empty() && (!identifier(c.writer)||writer.size()>60)))return {};
            return c;
        } catch (...) {return {};}
    }
    bool save(const fs::path& path) const {
        if(path.empty())return false;
        std::error_code ec;
        if(root.empty()){fs::remove(path,ec);return !ec;}
        if(!root.is_absolute() || (!writer.empty() && (!identifier(writer)||writer.size()>60)))return false;
        fs::create_directories(path.parent_path(),ec);
        if(ec)return false;
        auto tmp=path;tmp+=L".tmp."+std::to_wstring(GetCurrentProcessId());
        auto utf=root.u8string();
        std::ofstream file(tmp,std::ios::binary|std::ios::trunc);
        file.write(reinterpret_cast<const char*>(utf.data()),utf.size());
        file<<'\n'<<std::string(writer.begin(),writer.end())<<'\n';
        file.close();
        if(file && MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        fs::remove(tmp,ec);return false;
    }
    static Config load() {
        Config c{env(L"SAFARI2_DRIVE_DIR"),env(L"SAFARI2_DRIVE_WRITER")};
        if (c.root.empty()) return readSaved(settingsFile());
        if (!c.root.is_absolute()) return {};
        if (!identifier(c.writer) || c.writer.size()>60) c.writer.clear();
        return c;
    }
};
struct Batch {
    Rows visits;
    Rows unsent;
    bool unavailable=false;
};
class Reader {
    std::map<std::string,long long> latest;
    unsigned ticks=0;
    std::map<fs::path,std::pair<fs::file_time_type,uintmax_t>> versions;
public:
    Batch poll(Config config, Rows pending={},bool readingOnly=false) {
        Batch out;
        std::error_code ec;
        auto dir=config.root;
        if (!dir.is_absolute() || !fs::is_directory(dir,ec)) return {{},std::move(pending),true};
        if (!pending.empty() && (!identifier(config.writer) || config.writer.size()>60))
            return {{},std::move(pending),true};
        if (!pending.empty()) {
            auto path=dir/((readingOnly?L"reading-win-":L"s2-win-")+config.writer+L".tsv");
            auto status=fs::symlink_status(path,ec);
            std::string payload;
            for (auto& [stamp,url] : pending)
                if (exchange::web(url)) payload+=std::to_string(stamp)+"\t"+url+"\n";
            bool ready=status.type()==fs::file_type::not_found;
            uintmax_t size=0;
            if (fs::is_regular_file(status)) {
                size=fs::file_size(path,ec);
                ready=!ec && size<=exchange::limit;
                if(ready && size) {
                    std::ifstream tail(path,std::ios::binary);
                    char last=0;
                    ready=bool(tail.seekg(-1,std::ios::end).get(last));
                    // Invalidate a torn record before appending, never promote
                    // a truncated URL to a complete visit.
                    if (ready && last!='\n') payload.insert(0,"\t\n");
                }
            }
            if (ready && payload.size()<=exchange::limit-size) {
                std::ofstream file(path,std::ios::app|std::ios::binary);
                file<<payload;
                file.close();
                if (file) pending.clear();
            }
            out.unsent=std::move(pending);
            out.unavailable=!out.unsent.empty();
        }
        if (readingOnly) return out;
        ec.clear();
        // A cloud provider may replace a file while preserving both size and mtime.
        // Periodically invalidate the metadata cache without losing visit high-water marks.
        if (++ticks>=20) { versions.clear(); ticks=0; }
        std::map<std::string,long long> changed;
        auto upper=now()+86400000000LL;
        size_t budget=exchange::limit;
        int count=0;
        for (fs::directory_iterator it(dir,ec),end; !ec && it!=end; it.increment(ec)) {
            auto p=it->path();
            if (!feed(p.filename().wstring())) continue;
            if (++count>64) {out.unavailable=true; break;}
            std::error_code err;
            if (!fs::is_regular_file(it->symlink_status(err))) continue;
            auto length=it->file_size(err);
            if (err || length>exchange::limit) {out.unavailable=true; continue;}
            auto modified=it->last_write_time(err);
            if (err) continue;
            auto version=std::make_pair(modified,length);
            if (versions.contains(p) && versions[p]==version) continue;
            if (length>budget) {out.unavailable=true; continue;}
            budget-=length;
            std::ifstream file(p,std::ios::binary);
            std::string contents(size_t(length),'\0');
            if (!file.read(contents.data(),std::streamsize(length))) {out.unavailable=true; continue;}
            std::string_view input(contents);
            while (!input.empty()) {
                auto endline=input.find('\n');
                if (endline==input.npos) break; // An in-progress append must not create a partial visit.
                auto line=input.substr(0,endline);
                input.remove_prefix(endline+1);
                if (line.ends_with('\r')) line.remove_suffix(1);
                auto sep=line.find('\t');
                if (sep==line.npos || sep>18) continue;
                long long t=0;
                auto result=std::from_chars(line.data(),line.data()+sep,t);
                auto url=line.substr(sep+1);
                if (result.ec!=std::errc{} || result.ptr!=line.data()+sep || t<=0 || t>upper ||
                    !exchange::web(url) || !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,url.data(),int(url.size()),nullptr,0)) continue;
                auto key=webVisitKey(std::string(url));
                auto prior=latest.lower_bound(key);
                if (prior==latest.end() || prior->first!=key) {
                    if (latest.size()>=100000) {out.unavailable=true; continue;}
                    latest.emplace_hint(prior,key,t);
                } else {
                    if (prior->second>=t) continue;
                    prior->second=t;
                }
                changed[std::move(key)]=t;
            }
            // A partial tail needs another read only after file metadata changes
            // or the existing periodic full refresh.
            versions[p]=version;
        }
        if (ec) out.unavailable=true;
        out.visits.reserve(changed.size());
        for (const auto& [url,stamp] : changed) out.visits.emplace_back(stamp,url);
        std::sort(out.visits.rbegin(),out.visits.rend());
        return out;
    }
};
}
