#include "../src/drive.h"
#include <iostream>
#include <stdexcept>
#include <random>
using namespace safari::drive;
static int failed=0;
void expect(bool ok,const char* name) {
    std::cout<<(ok?"PASS ":"FAIL ")<<name<<"\n";
    if(!ok) ++failed;
}
using State=std::map<std::string,long long>;
void receive(State& local,const Batch& batch) {
    for(const auto& [t,url]:batch.visits) local[url]=std::max(local[url],t);
}
void replace(const fs::path& file,const std::string& body){
    std::ofstream f(file,std::ios::binary|std::ios::trunc);
    f<<body; f.close(); if(!f)throw std::runtime_error("cannot stage fixture");
}
int main(int argc,char** argv) try {
    if(argc!=2 || !fs::exists(fs::path(argv[1])/".synthetic-test")) return 1;
    fs::path d(argv[1]);
    auto dir=d/"replica";
    if(!fs::create_directory(dir)) return 1;
    Config cfg{dir,L"desktop"};
    Reader reader;
    auto file=dir/"s2-ios-phone.tsv";
    replace(file,"100\thttps://one.example/\n");
    auto stamp=fs::last_write_time(file);
    expect(reader.poll(cfg).visits.size()==1,"first delivery");
    replace(file,"101\thttps://two.example/\n");
    fs::last_write_time(file,stamp);
    bool delivered=false;
    for(int i=0;i<22;i++) {
        auto b=reader.poll(cfg);
        if(!b.visits.empty() && b.visits.front().second=="https://two.example/") delivered=true;
    }
    expect(delivered,"same size, same filesystem timestamp, different content");
    replace(file,"150\thttps://history.example/\n151\thttps://history.example/\n152\thttps://history.example/\n");
    auto events=reader.poll(cfg);
    expect(events.visits.size()==1 && events.visits.front().first==152,"one newest visit per URL per batch");
    auto bad=reader.poll({dir,L"bad/name"},{{200,"https://unsent.example/"}});
    expect(bad.unavailable && bad.unsent.size()==1,"invalid writer cannot silently acknowledge data");
    expect(Config{dir,L""}.writer.empty() && !fs::exists(dir/"s2-win-desktop.tsv"),"read-only receiver creates no files");
    replace(file,"-1\thttps://negative.example/\n999999999999999999\thttps://future.example/\n220\thttps://invalid.example/\xff\n221\thttps://user:pass@secret.example/\n");
    expect(reader.poll(cfg).visits.empty(),"reject invalid, far-future, malformed UTF-8 and userinfo rows");
    replace(file,"240\thttps://unrelated.example/\n");
    reader.poll(cfg);
    replace(file,"235\thttps://unrelated.example/\n");
    expect(reader.poll(cfg).visits.empty(),"older snapshot cannot replace newer visit");
    auto disabled=reader.poll({dir,L""},{{301,"https://test.example/"}});
    expect(disabled.unavailable && disabled.unsent.size()==1 && !fs::exists(dir/"s2-win-.tsv"),"missing opt-in retains queue without writing");
    auto interrupted=d/"interrupted";
    fs::create_directory(interrupted);
    auto own=interrupted/"s2-win-desktop.tsv";
    replace(own,"9\thttps://prior.example/\n10\thttps://unfinished.example");
    auto recovered=Reader{}.poll({interrupted,L"desktop"},{{11,"https://new.example/"}});
    expect(recovered.visits==Rows{{11,"https://new.example/"},{9,"https://prior.example/"}} &&
        recovered.unsent.empty(),"torn last row cannot swallow the next visit or create a false URL");
    fs::path crowded=d/"crowded";
    fs::create_directory(crowded);
    for(int i=0;i<65;++i) replace(crowded/("s2-ios-"+std::to_string(i)+".tsv"),"");
    expect(Reader{}.poll({crowded,L""}).unavailable,"64-feed limit produces warning");

    std::mt19937 rng(470);
    State ground;
    std::vector<std::vector<std::string>> snapshots(4);
    for(int device=0;device<4;device++){
        std::string log;
        for(int i=0;i<40;++i){
            auto url="https://bridge.example/article/"+std::to_string(rng()%37);
            long long t=1000+i*4+device;
            ground[url]=std::max(ground[url],t);
            log+=std::to_string(t)+"\t"+url+"\n";
            if(i%10==9)snapshots[device].push_back(log);
        }
    }
    bool converged=true, replay=true, reboot=true;
    const char* feeds[]={"s2-ios-iphoneA.tsv","s2-ios-iphoneB.tsv","s2-ios-ipad.tsv","s2-win-desktop.tsv"};
    for(int run=0;run<12;run++){
        auto r=d/("run"+std::to_string(run));
        fs::create_directory(r);
        Reader receiver;
        Config pc{r,L""};
        State state;
        std::vector<int> order;
        for(int k=0;k<16;k++)order.push_back(k);
        std::shuffle(order.begin(),order.end(),rng);
        for(int key:order){
            replace(r/feeds[key/4],snapshots[key/4][key%4]);
            receive(state,receiver.poll(pc));
        }
        for(int j=0;j<4;j++) replace(r/feeds[j],snapshots[j].back());
        receive(state,receiver.poll(pc));
        converged &= state==ground;
        replay &= receiver.poll(pc).visits.empty();
        State cold;receive(cold,Reader{}.poll(pc));reboot &= cold==ground;
    }
    expect(converged,"12 shuffled delivery orders for 160 visits on two iPhones, iPad and desktop");
    expect(replay,"replayed files produce no duplicate updates");
    expect(reboot,"restart with final files restores latest values");
    return failed?2:0;
} catch (...) {return 3;}
