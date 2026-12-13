#pragma once
#include "drive.h"

namespace safari::drive {
// Only saved two-way configurations may retain a queue between sessions.
inline fs::path retryPath(const Config& config) {
    auto file=Config::settingsFile();
    if (file.empty() || !identifier(config.writer) || config.writer.size()>60 ||
        !env(L"SAFARI2_DRIVE_DIR").empty()) return {};
    return file.parent_path()/(L"Unsent-"+config.writer+L".tsv");
}
inline void forgetRetries(const Config& config) {
    auto path=retryPath(config);
    std::error_code ec;
    if (!path.empty()) fs::remove(path,ec);
}
inline void storeRetries(const Config& config,const Rows& rows,bool readingOnly=false) {
    auto path=retryPath(config);
    if (path.empty()) return;
    auto saved=Config::readSaved(readingOnly?Config::readingSettings():Config::settingsFile());
    if (saved.writer!=config.writer || saved.root!=config.root) return;
    if (rows.empty()) {forgetRetries(config);return;}
    auto tmp=path;
    tmp+=L".tmp."+std::to_wstring(GetCurrentProcessId());
    std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
    auto folder=config.root.u8string();
    out.write(reinterpret_cast<const char*>(folder.data()),folder.size());
    out<<'\n';
    size_t count=0;
    for (const auto& [stamp,url]:rows) {
        if (stamp<=0 || !exchange::web(url)) continue;
        if (count++>=512) break;
        out<<stamp<<'\t'<<url<<'\n';
    }
    out.close();
    if (out && MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return;
    std::error_code ec;
    fs::remove(tmp,ec);
}
inline Rows restoreRetries(const Config& config) {
    auto path=retryPath(config);
    std::error_code ec;
    if (path.empty() || !fs::is_regular_file(fs::symlink_status(path,ec)) ||
        fs::file_size(path,ec)>5*1024*1024 || ec) return {};
    std::ifstream in(path,std::ios::binary);
    std::string line;
    auto folder=config.root.u8string();
    if(!std::getline(in,line) || line!=std::string_view(reinterpret_cast<const char*>(folder.data()),folder.size())) return {};
    Rows rows;
    while (rows.size()<512 && std::getline(in,line) && !in.eof()) {
        auto sep=line.find('\t');
        if (sep==line.npos || sep>18) continue;
        long long t=0;
        auto parsed=std::from_chars(line.data(),line.data()+sep,t);
        auto url=line.substr(sep+1);
        if(parsed.ec==std::errc{} && parsed.ptr==line.data()+sep && t>0 && t<=now()+86400000000LL &&
            exchange::web(url) && MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,url.data(),int(url.size()),nullptr,0))
            rows.emplace_back(t,std::move(url));
    }
    return rows;
}
}
