#include "../src/visit_merge.h"
#include "../src/start_page.h"
#include <iostream>
using namespace safari;
int main(int argc,char** argv) {
    if(argc!=3 || std::string(argv[2])!="https://closed.example/") return 1;
    namespace fs=std::filesystem;
    fs::path dir(argv[1]);
    if(!dir.is_absolute() || !fs::is_empty(dir)) return 2;
    constexpr long long t=1765512345678901LL;
    std::ofstream(dir/"s2-ios-phone.tsv",std::ios::binary)
        << t << '\t' << argv[2] << '\n' << t << '\t' << argv[2] << '\n';
    std::ofstream(dir/"s2-ios-tablet.tsv",std::ios::binary)
        << t-1 << "\thttps://CLOSED.example\n";
    drive::Reader reader;
    drive::Config cfg{dir,{}};
    std::vector<HistoryItem> rows;
    std::unordered_set<std::wstring> seen;
    int forwarded=0;
    auto poll=[&]{
        auto batch=reader.poll(cfg);
        return mergeVisits(rows,batch.visits,0,[&](const std::string& url,long long){
            ++forwarded;
            seen.insert(visitedKey(toUtf16(url)));
        });
    };
    poll();
    auto html=getStartPageHtml({{L"Closed",L"https://closed.example:443/"},
        {L"Different",L"https://closed.example:8443/"}},"test",seen);
    auto marker=html.find(">Visited</small>");
    auto first=rows.at(0);
    std::cout<<"rows="<<rows.size()<<" callbacks="<<forwarded<<" stamp="<<first.stamp
        <<" visited="<<(marker!=html.npos)<<" replay="<<poll()<<std::endl;
    if(rows.size()!=1 || forwarded!=1 || first.stamp!=t || first.time.wMilliseconds!=678 ||
        marker==html.npos || marker>html.find("Different") || html.find(">Visited</small>",marker+1)!=html.npos) return 3;
    std::ofstream(dir/"s2-ios-tablet.tsv",std::ios::binary|std::ios::app)
        << t+1 << "\thttps://Closed.example:443/\n" << t-3 << "\thttps://closed.example/\n";
    if(poll()!=1 || rows.size()!=1 || rows.front().stamp!=t+1 || poll()!=0) return 4;
    std::ofstream(dir/"s2-ios-tablet.tsv",std::ios::binary|std::ios::app)
        << t+2 << "\thttps://closed.example:8443/\n"
        << t+3 << "\thttps://closed.example/a\n"
        << t+4 << "\thttps://closed.example/A\n"
        << t+5 << "\thttps://closed.example/a?q=1\n"
        << t+6 << "\thttps://closed.example/a#link\n";
    if(poll()!=5 || rows.size()!=6 || seen.size()!=6) return 5;
    if(visitedKey(L"HTTP://Site.example:80?q=1")!=L"http://site.example/?q=1" ||
       visitedKey(L"https://[::1]:443")!=L"https://[::1]/" ||
       visitedKey(L"http://site.example:443")!=L"http://site.example:443/" ||
       visitedKey(L"https://site.example/a/")!=L"https://site.example/a/") return 6;
    std::cout<<"PASS newer visit, stale replay, distinct port, path case, query and fragment\n";
}
