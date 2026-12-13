#include "../src/visit_merge.h"
#include <iostream>
#include <set>
namespace safari {
std::wstring toUtf16(const std::string& s) {return {s.begin(),s.end()};}
std::wstring extractDomain(const std::wstring& s) {return s;}
}
using namespace safari;
int main() {
    std::vector<HistoryItem> sidebar;
    std::set<std::string> links;
    auto callback=[&](const auto& u,long long){links.insert(u);};
    drive::Rows input;
    for(int i=300;i>0;--i)
        input.emplace_back(i,"https://synthetic.example/"+std::to_string(i));
    if(mergeVisits(sidebar,input,0,callback)!=200 || links.size()!=300) return 1;
    if(sidebar.size()!=200 || sidebar.front().stamp!=300 || sidebar.back().stamp!=101) return 2;
    if(mergeVisits(sidebar,input,0,callback)!=0 || sidebar.size()!=200) return 3;
    if(mergeVisits(sidebar,{{301,input[10].second}},0,callback)!=1 || sidebar.front().stamp!=301) return 4;
    if(sidebar.size()!=200 || sidebar.back().stamp!=101) return 5;
    links.clear(); sidebar.clear();
    if(mergeVisits(sidebar,input,298,callback)!=2 || links.size()!=2) return 6;
    if(mergeVisits(sidebar,input,300,callback)!=0 || links.size()!=2) return 7;
    std::cout<<"PASS sidebar limit, 300 forwarded links, replay, move to latest, session clear barrier\n";
}
