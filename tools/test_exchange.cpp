#include "../src/history_exchange.h"
#include <iostream>
int main(int argc,char** argv) {
    using namespace safari::exchange;
    if(argc!=2 || !fs::exists(fs::path(argv[1])/".synthetic-test")) return 1;
    SetEnvironmentVariableA("SAFARI2_HISTORY_DIR",argv[1]);
    SetEnvironmentVariableW(L"SAFARI2_RECORD_HISTORY",nullptr);
    record("https://disabled.test/");
    SetEnvironmentVariableW(L"SAFARI2_RECORD_HISTORY",L"1");
    record("https://desktop.test/");
    record("file:///local");
    record("https://user:pass@example.test/");
    auto feed=folder()/L"visited.tsv";
    std::ofstream(feed,std::ios::binary|std::ios::app)
        << "124\thttps://complete.test/\r\n125\thttps://partial.test/";
    int n=0;
    read([&](long long t,const std::string& s){
        if (s=="https://desktop.test/" && t>0) n+=1;
        else if(s=="https://phone.test/" && t==123) n+=10;
        else if(s=="https://complete.test/" && t==124) n+=20;
        else n+=100;
    });
    std::cout<<n<<'\n';
    return n==31?0:2;
}
