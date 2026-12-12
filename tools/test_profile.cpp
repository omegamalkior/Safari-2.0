#include "../src/library.h"
#include "../src/drive.h"
#include "../src/start_page.h"
#include "../src/downloads.h"
#include <iostream>
#include <stdexcept>
using namespace safari;
namespace fs=std::filesystem;
static void require(bool passed,const char* name) {
    std::cout<<(passed?"PASS ":"FAIL ")<<name<<'\n';
    if(!passed)throw std::logic_error(name);
}
int main(int argc,char** argv) try{
    if(argc!=2 || !fs::exists(fs::path(argv[1])/".synthetic-test"))return 1;
    auto root=fs::absolute(argv[1]);
    SetEnvironmentVariableW(L"LOCALAPPDATA",root.c_str());
    SetEnvironmentVariableW(L"SAFARI2_DRIVE_DIR",nullptr);
    SetEnvironmentVariableW(L"SAFARI2_DRIVE_WRITER",nullptr);
    auto file=prefs::location();
    require(file.parent_path().parent_path()==root && drive::Config::load().root.empty(),"isolated first launch");
    auto folder=root/L"Pr\u00fcfung \u6771\u4eac";
    fs::create_directory(folder);
    drive::Config receive{folder,L""};
    auto config=drive::Config::settingsFile();
    require(receive.save(config) && drive::Config::load().root==folder && drive::Config::load().writer.empty(),"Unicode receive-only folder");
    drive::Config send{folder,L"desktop-test"};
    require(send.save(config)&&drive::Config::load().writer==send.writer,"send and receive survives restart");
    require(!drive::Config{folder,L"../invalid"}.save(config)&&drive::Config::load().writer==send.writer,"invalid change leaves previous config intact");
    require(drive::Config{}.save(config) && drive::Config::load().root.empty(),"disable exchange");
    prefs::Library a,b;
    a.mode=L"Dark";
    a.options.pageZoom=1.25;
    a.options.newTabSetting=L"Homepage";
    a.options.homepage=L"https://demo.example/?a=1&x=2";
    a.options.searchEngine=L"DuckDuckGo";
    a.bookmarks.emplace_back(L"\u65e5\u672c\u8a9e \"quotes\" <Book> & more",L"https://example.org/one?a=1&b=2");
    a.reading.emplace_back(L"Caf\u00e9",L"https://example.org/news");
    require(a.save(file)&&b.load(file)&&b.bookmarks==a.bookmarks&&b.reading==a.reading&&b.mode==L"Dark"&&b.options.pageZoom==1.25&&b.options.homepage==a.options.homepage,"favorites, reading list and preferences round trip");
    auto start=getStartPageHtml(b.bookmarks);
    auto seen=getStartPageHtml(b.bookmarks,"Receive only",{b.bookmarks.front().second,L"https://unlisted.example/"});
    require(start.find(">Visited</small>")==std::string::npos && seen.find(">Visited</small>")!=std::string::npos &&
        seen.find("unlisted.example")==std::string::npos,"only matching favorites expose visited status");
    require(start.find("&lt;Book&gt;")!=std::string::npos && start.find("?a=1&amp;b=2")!=std::string::npos,"live Favorites HTML escaping");
    require(decodeSetting(L"Empty%20Page")==L"Empty Page" && decodeSetting(L"%E6%9D%B1%26%25")==L"\u6771&%","settings URL decoding");
    require(normalizeInput(L"caf\u00e9 tea",b.options.searchEngine)==L"https://duckduckgo.com/?q=caf%C3%A9+tea","UTF-8 search engine query");
    a.bookmarks.clear();
    require(a.save(file)&&b.load(file)&&b.bookmarks.empty()&&b.reading.size()==1,"deleted bookmarks stay deleted");
    std::ofstream(file)<<"SafariTwo 1\nbad";
    require(!b.load(file)&&b.reading.size()==1,"reject truncated preferences without replacing live state");
    auto& downloads=DownloadsManager::instance();
    downloads.addDownload(1,L"fixture.txt",L"",L"https://example.org/file",100);
    downloads.updateProgress(1,25,100);
    require(downloads.hasActiveDownloads()&&downloads.items().front().progress()==0.25,"download progress");
    downloads.cancelDownload(1);
    downloads.clearCompleted();
    require(downloads.items().empty()&&!downloads.hasActiveDownloads(),"clear cancelled download");
    return 0;
} catch (...) {return 2;}
