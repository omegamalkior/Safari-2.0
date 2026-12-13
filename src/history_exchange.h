#pragma once
#include <windows.h>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace safari::exchange {
namespace fs = std::filesystem;
constexpr size_t limit = 32 * 1024 * 1024;
inline fs::path folder() {
    wchar_t buf[32768];
    DWORD size = GetEnvironmentVariableW(L"SAFARI2_HISTORY_DIR",buf,32768);
    if (!size || size>=32768) return {};
    fs::path dir(buf);
    std::error_code ec;
    if (!dir.is_absolute() || !fs::is_directory(dir,ec)) return {};
    return dir;
}
inline bool web(std::string_view s) {
    size_t start = s.starts_with("https://") ? 8 : s.starts_with("http://") ? 7 : 0;
    if (!start || s.size()>8192) return false;
    auto host = s.substr(start,s.find_first_of("/?#",start)-start);
    if (host.empty() || host.find('@')!=s.npos) return false;
    for (unsigned char c : s) if (c<=32 || c==127 || c=='\\') return false;
    return true;
}
template<class F> void read(F visit) {
    auto dir = folder();
    if (dir.empty()) return;
    for (auto leaf : {L"visited.tsv", L"windows.tsv"}) {
        auto path = dir/leaf;
        std::error_code ec;
        if (!fs::is_regular_file(fs::symlink_status(path,ec)) || fs::file_size(path,ec)>limit) continue;
        std::ifstream in(path,std::ios::binary);
        std::string line;
        for (int i=0;i<100000 && std::getline(in,line);++i) {
            // A writer may still be appending the last record.
            if (in.eof()) break;
            if (!line.empty() && line.back()=='\r') line.pop_back();
            auto pos = line.find('\t');
            if (pos==line.npos) continue;
            long long t=0;
            auto r=std::from_chars(line.data(),line.data()+pos,t);
            if (r.ec!=std::errc{} || r.ptr!=line.data()+pos || t<=0 || t>253402300799999999LL) continue;
            auto url=line.substr(pos+1);
            if (web(url)) visit(t,url);
        }
    }
}
inline void record(const std::string& url) {
    if (!web(url)) return;
    auto dir=folder();
    if (dir.empty() || GetEnvironmentVariableW(L"SAFARI2_RECORD_HISTORY",nullptr,0)!=2) return;
    wchar_t flag[2]{};
    if (GetEnvironmentVariableW(L"SAFARI2_RECORD_HISTORY",flag,2)!=1 || flag[0]!=L'1') return;
    auto path=dir/L"windows.tsv";
    std::error_code ec;
    auto status=fs::symlink_status(path,ec);
    if (status.type()!=fs::file_type::not_found &&
        (!fs::is_regular_file(status) || fs::file_size(path,ec)+url.size()+32>limit || ec)) return;
    using namespace std::chrono;
    auto t=duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
    std::ofstream(path,std::ios::app|std::ios::binary) << t << '\t' << url << '\n';
}
}
