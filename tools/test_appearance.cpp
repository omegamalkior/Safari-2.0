#include "../src/start_page.h"
#include "../src/settings_page.h"
#include <iostream>
namespace safari {
std::string toUtf8(const std::wstring& s) { return {s.begin(),s.end()}; }
}
int main() {
    using namespace safari;
    for(auto mode : {L"Light",L"Dark",L"Light"}) {
        appearance=mode;
        applyAppearance();
        const bool light=appearance==L"Light";
        if (colors::light!=light || compassResource(light)!=(light?101:102)) return 1;
        for(const auto& page : {getStartPageHtml(),getSettingsPageHtml()}) {
            if(page.find(light?compassLight():compassDark())==std::string::npos) return 2;
            if(page.find(light?compassDark():compassLight())!=std::string::npos) return 3;
            if((page.find("color-scheme:light")!=std::string::npos)!=light)return 4;
        }
        for (int size:{16,20,24,32,40,48,64}) {
            if (!compassIcon(size,light)) return 5;
        }
    }
    std::cout<<"PASS Light -> Dark -> Light, window icon lookup, Settings and Start Page assets\n";
}
