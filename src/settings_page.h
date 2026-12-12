#pragma once
#include "theme.h"
#include "logo_data.h"
#include "util.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
namespace safari {
struct BrowserSettings {
    bool showFullUrl=false;
    std::wstring searchEngine=L"Google";
    std::wstring newTabSetting=L"Start Page";
    std::wstring homepage=L"chronos:start";
    double pageZoom=1.0;
};
inline std::string htmlEscape(std::string_view in) {
    std::string out;
    for (char c:in) {
        switch(c){
        case '&':out+="&amp;";break;
        case '<':out+="&lt;";break;
        case '>':out+="&gt;";break;
        case '"':out+="&quot;";break;
        case 39:out+="&#39;";break;
        default:out+=c;
        }
    }
    return out;
}
inline std::wstring decodeSetting(const std::wstring& raw) {
    const auto in=toUtf8(raw);
    std::string bytes;
    auto hex=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;};
    for(size_t i=0;i<in.size();i++){
        if(in[i]=='%' && i+2<in.size()){
            int a=hex(in[i+1]),b=hex(in[i+2]);
            if(a>=0 && b>=0) { bytes+=char(16*a+b); i+=2; continue; }
        }
        bytes+=in[i];
    }
    return toUtf16(bytes);
}
inline std::string getSettingsPageHtml(const BrowserSettings& s=BrowserSettings{}) {
    std::string html=R"HTML(<!doctype html><html><head><meta charset="utf-8">
<title>Settings</title><meta name="viewport" content="width=device-width,initial-scale=1">
<style>
*{box-sizing:border-box}body{margin:0;font:15px 'Segoe UI',sans-serif;background:#19191d;color:#f6f6f8;color-scheme:dark}
main{margin:6vh auto;padding:0 24px 80px;max-width:770px}header{display:flex;align-items:center;gap:16px}
img{width:62px}h1{font-size:28px;letter-spacing:-1px;margin:0}h2{font-size:15px;margin:28px 4px 10px}
.group{border-radius:18px;border:1px solid #ffffff16;background:#29292e;overflow:hidden}
.row{display:flex;align-items:center;justify-content:space-between;gap:16px;min-height:56px;padding:12px 18px}
.row+.row{border-top:1px solid #ffffff17}select,input,button{padding:7px 12px;border-radius:9px;font:inherit;border:1px solid #8885}
button{background:#0071dc;color:white;cursor:pointer}input[type=text]{width:58%}input[type=checkbox]{accent-color:#147bff;width:20px;height:20px}
p{font-size:13px;line-height:1.5;opacity:.78;margin:10px 5px}small{opacity:.68}a{color:#358aed}
</style></head><body><main><header><img alt="" src="data:image/png;base64,)HTML";
    html+=colors::light?compassLight():compassDark();
    html+=R"HTML("><div><h1>Settings</h1><small>Safari 2.0 for Windows &nbsp; / &nbsp; Independent WebKit build</small></div></header>
<h2>General</h2><div class="group">)HTML";
    auto choose=[&](const char* label,const char* key,const std::wstring& value,std::initializer_list<const wchar_t*> entries){
        html+="<label class='row'>"+std::string(label)+"<select onchange=\"save('"+key+"',this.value)\">";
        for(auto choice:entries) html+=std::string("<option")+(choice==value?" selected>":">")+htmlEscape(toUtf8(choice))+"</option>";
        html+="</select></label>";
    };
    choose("Appearance","appearance",appearance,{L"System",L"Light",L"Dark"});
    choose("New tabs open with","newTab",s.newTabSetting,{L"Start Page",L"Homepage",L"Empty Page"});
    html+="<label class='row'>Homepage<input type=text maxlength=2048 onchange=\"save('homepage',this.value)\" value=\""+htmlEscape(toUtf8(s.homepage))+"\"></label>";
    choose("Search engine","searchEngine",s.searchEngine,{L"Google",L"DuckDuckGo",L"Bing",L"Yahoo",L"Ecosia"});
    html+="<label class='row'>Show full website address<input type=checkbox onchange=\"save('showFullUrl',this.checked)\" ";
    html+=s.showFullUrl?"checked></label>":"></label>";
    choose("Default page zoom","zoomPercent",std::to_wstring(int(std::lround(100*s.pageZoom)))+L"%",{L"50%",L"75%",L"90%",L"100%",L"110%",L"125%",L"150%",L"175%",L"200%",L"250%",L"300%"});
    html+=R"HTML(</div><h2>History and privacy</h2><div class="group">
<div class="row">Session history and finished downloads<button onclick="location.href='chronos:clear_all_data'">Clear session</button></div>
</div><p>Clearing a session leaves bookmarks, Reading List, website data and any separately enabled history exchange files in place. It does not delete downloaded files.</p>
<h2>Keyboard shortcuts</h2><div class="group"><div class="row">Find in page <b>Ctrl + F</b></div>
<div class="row">Bookmark this page <b>Ctrl + D</b></div><div class="row">Add to Reading List <b>Ctrl + Shift + D</b></div>
<div class="row">Restore the last closed tab <b>Ctrl + Shift + T</b></div>
<div class="row">History / Downloads <b>Ctrl + H / Ctrl + J</b></div></div>
<p>Based on Chronos Compass by Takayuushi and contributors. Not affiliated with Apple. This development build does not provide native Safari iCloud sync.</p>
</main><script>function save(key,val){location.href='chronos:setting?key='+key+'&val='+encodeURIComponent(val)}</script></body></html>)HTML";
    return themed(std::move(html));
}
}
