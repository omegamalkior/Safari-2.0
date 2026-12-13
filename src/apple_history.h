#pragma once
#include "visit_merge.h"

namespace safari::apple {
inline std::string quote(std::string_view value) {
    const char* digits="0123456789abcdef";
    std::string out="\"";
    for (unsigned char ch:value) {
        if (ch<32) {
            out+="\\u00";
            out+=digits[ch>>4];
            out+=digits[ch&15];
        } else {
            if (ch=='"' || ch=='\\') out+='\\';
            out+=char(ch);
        }
    }
    return out+'"';
}

// Use a new folder so the filename stays History.json and existing exports stay intact.
inline std::filesystem::path save(const std::filesystem::path& parent,const std::vector<HistoryItem>& history) {
    namespace fs=std::filesystem;
    std::error_code ec;
    if (!parent.is_absolute() || !fs::is_directory(parent,ec)) return {};
    auto now=drive::now();
    std::string data=R"({"metadata":{"browser_name":"Safari 2.0","browser_version":"2.0","data_type":"history","schema_version":1,"export_time_usec":)"
        +std::to_string(now)+R"(},"history":[)";
    size_t n=0;
    for (const auto& row:history) {
        auto url=toUtf8(row.url);
        if (!exchange::web(url) || row.stamp<=0 || row.stamp>now+86400000000LL) continue;
        if (n++) data+=',';
        data+="{\"url\":"+quote(url)+",\"time_usec\":"+std::to_string(row.stamp);
        if (!row.title.empty()) data+=",\"title\":"+quote(toUtf8(row.title.substr(0,512)));
        data+='}';
        if (n==200) break;
    }
    if (!n) return {};
    data+="]}";
    auto dir=parent/(L"Safari2-History-"+std::to_wstring(now));
    if (!fs::create_directory(dir,ec)) return {};
    auto tmp=dir/L"History.partial";
    auto final=dir/L"History.json";
    std::ofstream out(tmp,std::ios::binary);
    out.write(data.data(),data.size());
    out.close();
    if (out && MoveFileExW(tmp.c_str(),final.c_str(),MOVEFILE_WRITE_THROUGH)) return final;
    fs::remove(tmp,ec);
    fs::remove(dir,ec);
    return {};
}
}
