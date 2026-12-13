#include "../src/library.h"
#include "../src/apple_history.h"
#include "../src/drive.h"
#include "../src/retry.h"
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
    HistoryItem example{};
    example.url=L"https://example.org/?safari2=synthetic";
    example.title=L"Safari 2.0 \u2014 \"Test\" \u6771\u4eac";
    example.stamp=drive::now()-1000000;
    auto bad=example;
    bad.url=L"file:///skip";
    auto first=apple::save(root,{bad,example});
    require(first.filename()==L"History.json" && fs::is_regular_file(first),"Safari JSON written");
    auto other=apple::save(root,{example});
    require(!other.empty() && other!=first && fs::is_regular_file(first),"exports never overwrite earlier history");
    require(apple::save(root,{bad}).empty(),"no file for invalid visits");
    auto file=prefs::location();
    require(file.parent_path().parent_path()==root && drive::Config::load().root.empty(),"isolated first launch");
    auto folder=root/L"Pr\u00fcfung \u6771\u4eac";
    fs::create_directory(folder);
    drive::Config receive{folder,L""};
    auto config=drive::Config::settingsFile();
    auto readingFolder=root/L"Reading";
    fs::create_directory(readingFolder);
    drive::Config readingShare{readingFolder,L"dedicated"};
    require(readingShare.save(drive::Config::readingSettings()) && drive::Config::load().root.empty(),
            "Reading List sharing leaves history off");
    drive::Rows saves{{drive::now(),"https://example.org/saved?item=7"}};
    drive::storeRetries(readingShare,saves,true);
    require(drive::restoreRetries(readingShare)==saves,"Reading List retry queue survives restart");
    auto sent=drive::Reader{}.poll(readingShare,saves,true);
    require(!sent.unavailable && sent.unsent.empty() && sent.visits.empty() &&
            fs::exists(readingFolder/L"reading-win-dedicated.tsv") &&
            !fs::exists(readingFolder/L"s2-win-dedicated.tsv"),"saved URLs go only to Reading List feed");
    require(drive::Reader{}.poll({readingFolder,L""}).visits.empty(),"ordinary history never imports Reading List saves");
    std::ifstream stream(readingFolder/L"reading-win-dedicated.tsv",std::ios::binary);
    std::string line;
    require(std::getline(stream,line) && line==std::to_string(saves[0].first)+"\t"+saves[0].second,
            "Reading List feed preserves time, path and query");
    auto offline=drive::Reader{}.poll({root/L"absent",L"dedicated"},saves,true);
    require(offline.unavailable && offline.unsent==saves,"unavailable Reading List folder keeps saves queued");
    drive::forgetRetries(readingShare);
    require(drive::Config{}.save(drive::Config::readingSettings()),"disable Reading List separately");
    require(receive.save(config) && drive::Config::load().root==folder && drive::Config::load().writer.empty(),"Unicode receive-only folder");
    drive::Config send{folder,L"desktop-test"};
    require(send.save(config)&&drive::Config::load().writer==send.writer,"send and receive survives restart");
    drive::Rows pending{{drive::now(),"https://example.org/retry"}};
    drive::storeRetries(send,pending);
    require(drive::restoreRetries(drive::Config::load())==pending,"retry survives restart with original timestamp");
    require(drive::restoreRetries(receive).empty() && drive::restoreRetries({root,send.writer}).empty(),
        "retry isolated from receive-only and different folders");
    drive::forgetRetries(send);
    require(drive::restoreRetries(send).empty(),"cleared queue does not replay");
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
    auto incoming=root/L"Snapshots";
    fs::create_directory(incoming);
    std::ofstream(incoming/"Reading-iPhone.txt",std::ios::binary)<<"\xef\xbb\xbfhttps://phone.example/path?x=1&y=2\r\nhttps://phone.example/path?x=1&y=2\nfile:///tmp\n";
    std::ofstream(incoming/"iPad.txt")<<"https://tablet.example/test";
    std::ofstream(incoming/"other.txt")<<"https://unrelated.example/";
    auto shared=shortcuts::read(incoming);
    require(shared.found && !shared.issue && shared.links.size()==2,"Shortcuts accepts BOM and CRLF, filters duplicate and unrelated links");
    auto landing=getStartPageHtml({},"",{},&shared);
    require(landing.find("iPhone Reading List")!=landing.npos && landing.find("iPad tabs")!=landing.npos &&
            landing.find("?x=1&amp;y=2")!=landing.npos && landing.find("?x=1&y=2")==landing.npos,"separate labels and escaped destinations");
    require(drive::Reader{}.poll({incoming,L""}).visits.empty(),"Shortcuts links never enter visit history");
    std::ofstream(incoming/"iPad.txt",std::ios::trunc)<<"";
    require(shortcuts::read(incoming).links.size()==1,"empty snapshot removes stale entries");
    auto shortcutOut=root/L"Outbox";
    fs::create_directory(shortcutOut);
    drive::Config dest{shortcutOut,L"shortcut-sample"};
    require(shortcuts::publish(dest,saves) && shortcuts::publish(dest,saves) &&
        std::distance(fs::directory_iterator(shortcutOut),fs::directory_iterator{})==1,"retry produces one complete Shortcuts file");
    require(!shortcuts::publish(dest,{{saves[0].first,"https://other.example/"}}),"conflicting save never overwrites existing URL");
    auto rootLink=getStartPageHtml({{L"Homepage",L"https://Example.org"}},"", {L"https://example.org/"});
    require(rootLink.find(">Visited</small>")!=std::string::npos,"bare host Favorite matches canonical URL");
    auto pathLink=getStartPageHtml({{L"Article",L"https://example.org/Article"}},"", {L"https://example.org/article"});
    require(pathLink.find(">Visited</small>")==std::string::npos,"case-sensitive paths stay separate");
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
