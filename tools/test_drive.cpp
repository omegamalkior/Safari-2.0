#include "../src/drive.h"
#include <iostream>
#include <stdexcept>
using namespace safari::drive;
void check(bool v){if (!v) throw std::runtime_error("failed");}
int main(int argc,char** argv) try {
    if (argc!=2 || !fs::exists(fs::path(argv[1])/".synthetic-test")) return 1;
    fs::path dir(argv[1]);
    auto write=[&](const char* leaf,const char* s){
        std::ofstream(dir/leaf,std::ios::binary|std::ios::app)<<s;
    };
    Reader reader;
    Config cfg{dir,L"pc1"};
    auto a=reader.poll(cfg);
    check(!a.unavailable && a.visits.size()==1 && a.visits.front().second=="https://phone.example/first");
    check(reader.poll(cfg).visits.empty());
    write("s2-ios-tablet.tsv","25\thttps://tablet.example/a\n11\thttps://phone.example/first\n26\thttps://part");
    write("s2-ios-secondary.tsv","24\thttps://second.example/\n27\tfile:///test\n28\thttps://u:p@example.org/\n");
    write("other.tsv","22\thttps://ignore.example/\n");
    auto b=reader.poll(cfg);
    check(b.visits.size()==2 && b.visits.front().first==25);
    write("s2-ios-tablet.tsv","ial.example/\n");
    auto c=reader.poll(cfg);
    check(c.visits.size()==1 && c.visits[0].second=="https://partial.example/");
    auto d=reader.poll({dir/"offline",L"pc1"},{{30,"https://desktop.example/"}});
    check(d.unavailable && d.unsent.size()==1);
    auto e=reader.poll(cfg,d.unsent);
    check(!e.unavailable && e.unsent.empty() && e.visits.size()==1 && e.visits[0].first==30);
    check(reader.poll(cfg).visits.empty());
    write("s2-ios-tablet.tsv","51\thttps://phone.example/first\n");
    check(reader.poll(cfg).visits.at(0).first==51);
    check(!identifier(L"../invalid") && !feed(L"other.tsv"));
    std::cout<<"PASS multi-device, stale update, partial append, invalid rows, offline retry, replay\n";
    return 0;
} catch (...) {return 2;}
