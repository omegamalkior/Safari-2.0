#pragma once
#include "drive.h"
#include <unordered_set>

namespace safari::shortcuts {
namespace fs=std::filesystem;
inline fs::path settings() {
    auto file=drive::Config::settingsFile();
    return file.empty()?file:file.parent_path()/L"PhoneTabs.cfg";
}
struct Snapshot {
    std::vector<std::pair<std::string,std::string>> links;
    bool issue=false;
    bool found=false;
    bool operator==(const Snapshot&) const=default;
};
inline bool acceptable(const std::string& url) {
    return exchange::web(url) && url.find_first_of("\"<>")==url.npos &&
        MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,url.data(),int(url.size()),nullptr,0)>0;
}
inline Snapshot read(const fs::path& dir) {
    Snapshot result;
    std::error_code ec;
    if(!dir.is_absolute() || !fs::is_directory(dir,ec)){result.issue=true;return result;}
    for (std::string stem:{"iPhone","iPhone-2","iPad","iPad-2","Reading-iPhone","Reading-iPhone-2","Reading-iPad","Reading-iPad-2"}) {
        auto file=dir/(stem+".txt");
        auto device=stem.starts_with("Reading-")?stem.substr(8)+" Reading List":stem+" tabs";
        auto st=fs::symlink_status(file,ec);
        if (st.type()==fs::file_type::not_found) continue;
        if (ec || !fs::is_regular_file(st)){result.issue=true;continue;}
        auto len=fs::file_size(file,ec);
        if(ec || len>512*1024){result.issue=true;continue;}
        std::ifstream stream(file,std::ios::binary);
        std::string data(size_t(len),'\0');
        if (!stream.read(data.data(),std::streamsize(len))){result.issue=true;continue;}
        result.found=true;
        std::string_view rest(data);
        if(rest.starts_with("\xef\xbb\xbf"))rest.remove_prefix(3);
        std::unordered_set<std::string> seen;
        while(!rest.empty() && seen.size()<50) {
            auto pos=rest.find('\n');
            auto line=rest.substr(0,pos);
            rest.remove_prefix(pos==rest.npos?rest.size():pos+1);
            if(line.ends_with('\r'))line.remove_suffix(1);
            std::string url(line);
            if(acceptable(url) && seen.insert(url).second)result.links.emplace_back(device,url);
        }
    }
    return result;
}

// One complete text file per deliberate save, published only after close.
inline bool publish(const drive::Config& cfg,const drive::Rows& rows) {
    std::error_code ec;
    if (!cfg.root.is_absolute() || !fs::is_directory(cfg.root,ec) ||
        !cfg.writer.starts_with(L"shortcut-") || !drive::identifier(cfg.writer))return false;
    for (const auto& [stamp,url]:rows) {
        if(stamp<=0 || !acceptable(url))return false;
        auto key=L"Safari2-"+cfg.writer+L"-"+std::to_wstring(stamp);
        auto dest=cfg.root/(key+L".txt");
        auto bytes=url+"\n";
        auto status=fs::symlink_status(dest,ec);
        if(status.type()!=fs::file_type::not_found) {
            if(ec || !fs::is_regular_file(status) || fs::file_size(dest,ec)!=bytes.size() || ec)return false;
            std::ifstream previous(dest,std::ios::binary);
            std::string stored(bytes.size(),'\0');
            if (!previous.read(stored.data(),stored.size()) || stored!=bytes)return false;
            continue;
        }
        auto temp=cfg.root/(key+L"."+std::to_wstring(GetCurrentProcessId())+L".partial");
        std::ofstream f(temp,std::ios::binary|std::ios::trunc);
        f<<bytes;
        f.close();
        if(!f || !MoveFileExW(temp.c_str(),dest.c_str(),MOVEFILE_WRITE_THROUGH)) {
            fs::remove(temp,ec);
            return false;
        }
    }
    return true;
}
}
