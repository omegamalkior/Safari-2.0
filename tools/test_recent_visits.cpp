#include "../src/drive.h"
#include <iostream>
#include <random>
#include <stdexcept>

using namespace safari;

static void require(bool ok) {
    if (!ok) throw std::runtime_error("recent visit check failed");
}

// Compare every update to a small independent reference model.
template<size_t N>
static void replay() {
    RecentVisits<std::string,N> index;
    std::map<std::string,long long> wanted;
    std::mt19937 sequence(51);
    for (int i=0; i<5000; ++i) {
        if (i%797==0) {
            index.clear();
            wanted.clear();
        }
        auto key=std::to_string(sequence()%71);
        auto stamp=static_cast<long long>(sequence()%23+1);
        auto prior=wanted;
        wanted[key]=std::max(wanted[key],stamp);
        if (wanted.size()>N) {
            auto victim=std::min_element(wanted.begin(),wanted.end(),[](auto& a,auto& b) {
                return a.second!=b.second ? a.second<b.second : a.first>b.first;
            });
            wanted.erase(victim);
        }
        std::string removed;
        index.record(key,stamp,[&](const auto& old){ removed=old; });
        require(index.size()==wanted.size());
        for (auto& [url,t]:index) require(wanted.at(url)==t);
        for (auto& [url,t]:prior)
            require(wanted.contains(url) || removed==url);
        if (!removed.empty()) require(prior.contains(removed) && !wanted.contains(removed));
    }
}

int main(int argc,char** argv) try {
    namespace fs=std::filesystem;
    if (argc!=2 || !fs::path(argv[1]).is_absolute() || !fs::is_empty(argv[1])) return 1;
    replay<1>();
    replay<2>();
    replay<32>();
    drive::Config cfg{fs::path(argv[1]),{}};
    drive::Reader reader;
    auto file=cfg.root/"s2-ios-alpha.tsv";
    {
        std::ofstream out(file,std::ios::binary);
        // Oldest-first delivery must trim stale entries in the same batch.
        for (int i=1;i<=100005;++i)
            out<<i<<"\thttps://closed.example/"<<i<<"\n";
        require(bool(out));
    }
    auto initial=reader.poll(cfg);
    require(!initial.unavailable && initial.visits.size()==100000);
    require(initial.visits.front().first==100005 && initial.visits.back().first==6);
    require(reader.poll(cfg).visits.empty());
    auto second=cfg.root/"s2-ios-beta.tsv";
    std::ofstream(second,std::ios::binary)
        <<"1\thttps://late.example/\n"
        <<"100006\thttps://closed.example/6\n"
        <<"100007\thttps://new.example/\n"
        <<"100007\thttps://new.example/\n"
        <<"100008\thttps://part";
    auto next=reader.poll(cfg);
    require(!next.unavailable && next.visits.size()==2);
    require(next.visits[0].first==100007 && next.visits[1].first==100006);
    std::ofstream(second,std::ios::binary|std::ios::app)<<"ial.example/\n";
    auto tail=reader.poll(cfg);
    require(!tail.unavailable && tail.visits.size()==1 && tail.visits[0].second=="https://partial.example/");
    for (int i=0;i<22;++i) require(reader.poll(cfg).visits.empty());
    std::cout<<"PASS bounded index, ties, refresh, clear, 100005 arrivals, replay, stale and partial writes\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 2;
}
