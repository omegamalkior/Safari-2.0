#pragma once
#include "theme.h"
#include "shortcuts.h"
#include "visit_key.h"

#include <string>
#include <vector>
#include <unordered_set>
#include "settings_page.h"
#include "logo_data.h"

namespace safari {

inline std::string getStartPageHtml(const std::vector<std::pair<std::wstring,std::wstring>>& favorites={},const char* status="History exchange is off",const std::unordered_set<std::wstring>& visited={},const shortcuts::Snapshot* phone=nullptr) {
    std::string html = R"HTML(<!doctype html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Start Page</title>
<style>
  *{box-sizing:border-box}
  html,body{margin:0;min-height:100%;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI Variable Text","Segoe UI",system-ui,sans-serif;color:#f5f5f7}
  body{
    background:
      radial-gradient(1100px 640px at 18% -8%,rgba(76,201,176,.15),transparent 62%),
      radial-gradient(900px 560px at 92% 0%,rgba(110,120,230,.14),transparent 58%),
      linear-gradient(180deg,#242428,#161619);
    background-attachment:fixed;
    display:flex;flex-direction:column;align-items:center;padding:50px 24px;
  }
  .container{max-width:820px;width:100%}
  .app-header{display:flex;flex-direction:column;align-items:center;gap:10px;margin-bottom:34px}
  .chronos-logo{width:88px;height:88px;object-fit:contain;filter:drop-shadow(0 8px 24px rgba(0,0,0,0.5))}
  .app-title{font-size:26px;font-weight:700;letter-spacing:-.02em;color:#f5f5f7;margin:0}
  .app-sub{font-size:12px;color:#8e8e93;letter-spacing:.06em;text-transform:uppercase}

  h2{font-size:17px;font-weight:700;letter-spacing:-.01em;margin:0 0 20px;color:#f5f5f7}
  .grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(96px,1fr));gap:24px 16px}
  .fav{display:flex;flex-direction:column;align-items:center;gap:9px;text-decoration:none;color:#f5f5f7;transition:transform .15s ease}
  .fav:hover{transform:translateY(-2px)}
  .icon{width:68px;height:68px;border-radius:16px;display:grid;place-items:center;color:#fff;font-size:28px;font-weight:600;
        box-shadow:0 3px 12px rgba(0,0,0,.35),inset 0 1px 1px rgba(255,255,255,.2)}
  .label{max-width:96px;text-align:center;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:12px;color:#e1e1e6}
  .privacy{margin-top:48px;background:rgba(255,255,255,.05);border:1px solid rgba(255,255,255,.08);border-radius:14px;padding:18px 22px;display:flex;align-items:center;gap:16px}
  .shield{width:32px;height:32px;fill:#2997ff}
  .priv-title{font-size:14px;font-weight:600;margin:0 0 3px}
  .priv-sub{font-size:12px;color:#8e8e93;margin:0}
  .engine{margin-top:36px;text-align:center;color:#6e6e73;font-size:11px;letter-spacing:.15em;text-transform:uppercase}
</style>
</head>
<body>
<div class="container">
  <div class="app-header">
    <img class="chronos-logo" src="data:image/png;base64,)HTML";
    html += colors::light ? compassLight() : compassDark();
    html += R"HTML(" alt="Safari 2.0 Logo">
    <h1 class="app-title">Safari 2.0</h1>
    <div class="app-sub">WebKit for Windows</div>
  </div>

  )HTML";
    if (phone) {
        html+="<h2>From Apple Shortcuts</h2><div style='max-height:200px;overflow:auto'>";
        if(phone->issue) html+="<p>Check that your link files are available offline.</p>";
        if(phone->links.empty() && !phone->issue)
            html+=phone->found?"<p>No shared links.</p>":"<p>Waiting for an iPhone or iPad snapshot.</p>";
        for(const auto& [device,url]:phone->links) {
            auto end=url.find_first_of("?#");
            auto label=url.substr(0,end);
            html+="<a class='label' rel='noreferrer' style='display:block;text-align:left;max-width:100%;padding:9px 0;font-size:14px;text-decoration:none' href=\""+
                htmlEscape(url)+"\"><b style='color:#3087ea'>"+htmlEscape(device)+"</b> &nbsp;"+htmlEscape(label)+"</a>";
        }
        html+="</div>";
    }
    html+=R"HTML(  <h2>Favorites</h2>
  <div class="grid">
  )HTML";
    size_t number=0;
    for(auto& [title,url]:favorites){
        if(number>=24)break;
        auto label=title.empty()?url:title;
        html+="<a class='fav' href=\""+htmlEscape(toUtf8(url))+"\"><div class='icon' style='background:linear-gradient(145deg,hsl("+
            std::to_string((number*83+207)%360)+",70%,55%),hsl("+std::to_string((number*83+232)%360)+",65%,38%))'>"+
            htmlEscape(toUtf8(label.substr(0,1)))+"</div><div class='label' style='max-width:100px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis'>"+
            htmlEscape(toUtf8(label))+"</div></a>";
        if (visited.contains(visitedKey(url))) {
            auto pos=html.rfind("</a>");
            html.insert(pos,colors::light?"<small style='color:#673ab7'>Visited</small>":"<small style='color:#ceb0ff'>Visited</small>");
        }
        ++number;
    }
    if (!number) html+="<div style='grid-column:1/-1'>Press Ctrl + D to add a favorite.</div>";
    html+=R"HTML(</div><div class="privacy"><div>
    <div class="priv-title">)HTML";
    html+=status;
    html+=R"HTML(</div><div class="priv-sub">Use the page menu to configure iCloud Drive exchange. Ctrl + H opens history.</div>
    </div></div>
  <div class="engine">Safari 2.0 &bull; WebKit for Windows</div>
</div>
</body>
</html>)HTML";
    return themed(std::move(html));
}

} // namespace safari
