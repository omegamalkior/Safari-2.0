# Safari 2.0

An unofficial Windows fork of [Chronos Compass by Takayuushi](https://github.com/Takayuushi/Safari-Windows). Full credit for the original browser, its design, and its implementation goes to Takayuushi and everyone who contributed to that project. Thanks to [Lumen](https://github.com/Experimental1X/Lumen-webkit) for the Windows WebKit SDK and to the [WebKit project](https://webkit.org/) for the engine.

Independent of Apple. Native Safari iCloud sync is currently unavailable.

## Experimental Windows branch

This branch includes a Light, Dark and System appearance selector in Settings > General. It follows Windows by default and manual choices last for the session. The sidebar uses the full height of the window. Its title menu switches between History, Bookmarks and Reading List. The tab strip disappears with a single tab. The running window uses white and silver-white circular icon rims in Light and Dark mode. System follows Windows. Both icon groups contain 16 sizes. Pinned shortcuts can retain a cached, static icon. The two standalone choices are [Light](resources/app.ico) and [Dark](resources/app-dark.ico). This is an independent design, with no Apple signing or endorsement.

### Multi-device visits through iCloud Drive

The [iOS companion and setup notes](ios/README.md) describe a prototype for exchanging **new visits** between consenting devices. It uses a dedicated folder under iCloud Drive. The Windows side checks the folder in the background. Each device writes its own file. Recording is disabled by default. Existing browsing history still requires an explicit export.

The Apple transport, native WebKit coloring, iOS extension and device installation require testing. This branch has no access to the private Safari iCloud database. It cannot insert records directly into iOS Safari history, mirror deletions, or synchronize iCloud Keychain. Opening a link in the companion uses the device's chosen browser.

### Window controls

The red control closes the window. Yellow minimizes it. Green toggles full screen on the current monitor. Alt-click green for Windows maximize or restore. Drag off a pressed control to cancel. F11 toggles full screen and Esc exits it.

Ctrl+L selects the address field. Ctrl+M minimizes. Ctrl+Shift+S toggles the sidebar. Ctrl+Tab and Ctrl+Shift+Tab cycle through tabs. Ctrl+1 through Ctrl+8 select tabs and Ctrl+9 selects the last one. Alt+Left and Alt+Right navigate history.

### Optional history transfer

This prototype uses [Apple's history export format](https://developer.apple.com/documentation/safariservices/importing-data-exported-from-safari). It cannot join native Safari sync. It does not connect to an Apple account, transfer passwords or cookies, merge deletions, or exchange open tabs, bookmarks or Reading List items.

1. Use history-only exports from the devices you want to combine. Keep separate profiles separate. You can move those ZIPs through a private iCloud Drive folder. Wait for the files to be available locally.
2. Create an empty private local folder outside any source repository. Use a separate folder per profile. Close the browser before merging.
3. With Python 3.13 run the following example, replacing the sample paths. Include every current source on each run.

~~~powershell
py -3.13 tools/history.py C:\Private\Profile1 C:\Exports\Phone.zip C:\Exports\Tablet.zip
$env:SAFARI2_HISTORY_DIR = 'C:\Private\Profile1'
~~~

Launch your own build from that shell. The browser reads visited.tsv and windows.tsv at startup and shows up to 200 recent URLs. The WebKit history callback supplies visited links. Actual coloring depends on WebKit and page styles and remains unverified.

Windows recording is off by default. Setting SAFARI2_RECORD_HISTORY to 1 in the same shell before launch opts into logging web URLs, including query strings, to windows.tsv. This branch offers no private browsing exclusion. **These files contain plaintext browsing history.** Keep them private. Session clearing does not delete them. To remove transferred data, close the browser, remove the exchange files in your private folder and exclude old exports from future merges.

To prepare a return ZIP, repeat the merge with --export followed by a new output filename ending in .zip. Import manually on the target device. The exported file contains just History.json with the latest timestamp per URL. Verify on a disposable profile before relying on it. Apple's importer and live iCloud Drive have not been tested. A ZIP with multiple profiles requires selecting the profile's individual history JSON separately. The file limit is 32 MiB per history input and the merged list is limited to 100,000 URLs.

A selected device file such as s2-win-desk.tsv may also be passed in place of a ZIP to prepare a return import. The folder and inputs must be dedicated to a single profile. Avoid storing these files in Git.

### Testing iCloud Drive before signing the companion

The [transport drill](tools/DRIVE-TEST.md) checks only synthetic files. It never searches for iCloud or opens a browser profile.

### Headless checks

~~~powershell
py -3.13 -B tools/test_history.py
py -3.13 -B tools/test_probe.py
clang++ -std=c++20 -static -DNOMINMAX tools/test_replication.cpp -o test_replication.exe
py -3.13 -B tools/test_replication.py ./test_replication.exe
clang++ -std=c++20 -static -DNOMINMAX tools/test_merge.cpp -o test_merge.exe
./test_merge.exe
clang++ -std=c++20 -static -DNOMINMAX tools/test_drive.cpp -o test_drive.exe
node tools/test_drive.mjs ./test_drive.exe
windres -I resources resources/browser.rc -O coff -o icon.o
clang++ -std=c++20 -static tools/test_icon.cpp icon.o -o test_icon.exe -luser32 -lgdi32
./test_icon.exe
clang++ -std=c++20 -static -DUNICODE -D_UNICODE -DNOMINMAX -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 tools/test_appearance.cpp icon.o -o test_appearance.exe -luser32 -lgdi32 -ladvapi32
./test_appearance.exe
clang++ -std=c++20 -static -DNOMINMAX tools/test_exchange.cpp -o test_exchange.exe
py -3.13 -B tools/test_native.py .\test_exchange.exe
~~~

The tests use synthetic visits only. The full WebKit application has not been built or tested on this branch. The inherited build target is still called Chronos.exe.

## Original project documentation

# Chronos Compass for Windows (Apple WebKit)

An authentic, ultra-lightweight recreation of Apple Safari for Windows, powered by **Apple WebKit (WebKit2 WinCairo C++)**.

> **No Chromium. No Blink. No Electron. Pure native WebKit.**

---

## ✨ Features

- **Apple WebKit Engine**: Powered by WebKit2 with modern CSS, ES6, and intelligent tracking prevention.
- **macOS Glassmorphic Chrome**:
  - Borderless window with DWM glass integration and no Windows titlebar.
  - Interactive macOS traffic light buttons (Close, Minimize, Zoom).
  - Unified Smart Search Field (domain centering on idle, SSL lock, reader button, reload/stop).
  - Apple Safari Separate Tab Bar with rounded pill cards, site favicons, circular hover close buttons, and `+` new tab button.
- **Authentic macOS Sidebar & Settings**:
  - 📖 **Bookmarks**: Seeded with Apple, Google, YouTube, GitHub, Wikipedia, Reddit, etc., with squircle icons.
  - 👓 **Reading List**: Save and browse articles with live snippets.
  - 🕒 **History**: Timestamped browsing history (`12:56 PM`) with one-click **"Clear History…"** action.
  - ⚙️ **Settings (`chronos:settings`)**: Integrated Settings button at the bottom of the sidebar with authentic macOS Safari multi-tab preferences (General, Tabs, Privacy, Advanced).
- **Floating Downloads Popover**:
  - Clicking the toolbar download button opens a floating macOS-style mini panel right beneath the icon.
  - Intercepts binary downloads (`.msixbundle`, `.zip`, `.exe`, etc.) and downloads them directly without displaying raw binary data.
  - Shows file icon, truncated filename, progress bar, byte counts, and a magnifier button to **"Show in File Explorer"**.
- **Chronos Compass Start Page**:
  - Built-in Favorites grid with glassmorphic cards and Privacy Report.

---

## 🏗️ Architecture

- **Language:** C++20
- **Engine:** WebKit2 (WinCairo port) via `WKViewCreate` and `WKPageRef`
- **UI & Graphics:** Native Win32 + GDI+ high-DPI rendering
- **Build System:** CMake + MSVC

---

## 📦 Building with GitHub Actions

Every commit to `main` triggers an automated GitHub Actions build:
1. Downloads the WebKit WinCairo SDK.
2. Compiles `Chronos.exe` with MSVC C++20.
3. Bundles `Chronos.exe` with all WebKit runtime DLLs into the `Chronos Compass` folder.
4. Packages and uploads `Chronos-Compass-Windows-x64.zip` for immediate download.
