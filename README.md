# Safari 2.0

An unofficial Windows fork of [Chronos Compass by Takayuushi](https://github.com/Takayuushi/Safari-Windows). Full credit for the original browser, its design, and its implementation goes to Takayuushi and everyone who contributed to that project. Thanks to [Lumen](https://github.com/Experimental1X/Lumen-webkit) for the Windows WebKit SDK and to the [WebKit project](https://webkit.org/) for the engine.

Independent of Apple. Native Safari iCloud sync is currently unavailable.

## Experimental Windows branch

This branch includes a Light, Dark and System appearance selector in Settings > General. It follows Windows by default and saves manual choices across restarts. The sidebar uses the full height of the window. Its title menu switches between History, Bookmarks and Reading List. The tab strip disappears with a single tab. The running window uses white and silver-white circular icon rims in Light and Dark mode. System follows Windows. Both icon groups contain 16 sizes. Pinned shortcuts can retain a cached, static icon. The two standalone choices are [Light](resources/app.ico) and [Dark](resources/app-dark.ico). This is an independent design, with no Apple signing or endorsement.

### YouTube on Windows

YouTube opens inside a WebView2 tab because this WinCairo build lacks MediaSource support. Install the Microsoft Edge WebView2 Runtime if it is missing. Media tabs use their own local profile and sign-ins. Normal WebKit tabs keep their existing data. Camera, microphone and similar permission requests are denied in media tabs.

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
3. With Python 3.13 run the following example, replacing the sample paths. By default each run replaces visited.tsv using all supplied sources and windows.tsv. Include every current source on each run.

For incremental imports, append --merge-existing to keep earlier visits from this profile, including pages whose tabs have closed. This keeps the newest timestamp per URL and can retain visits deleted elsewhere. Omit the flag to rebuild from current sources. This tool only sees visits in the files provided. It cannot recover missing visits from closed tabs or reconstruct a tab session.

~~~powershell
py -3.13 tools/history.py C:\Private\Profile1 C:\Exports\Phone.zip C:\Exports\Tablet.zip
$env:SAFARI2_HISTORY_DIR = 'C:\Private\Profile1'
~~~

Launch your own build from that shell. The browser reads visited.tsv and windows.tsv at startup and shows up to 200 recent URLs. The WebKit history callback supplies visited links. The Windows Favorites marker responded to a synthetic phone feed. Native website links remained uncolored in the stock WinCairo test. The [candidate WebKit patch](tools/wincairo-visited.patch) connects the Windows view to the process pool store used by WKContextAddVisitedLink. It passes git apply --check at the pinned revision. It has not been compiled or included in this SDK. Use a separate process pool per profile.

Windows recording is off by default. Setting SAFARI2_RECORD_HISTORY to 1 in the same shell before launch opts into logging web URLs, including query strings, to windows.tsv. This branch offers no private browsing exclusion. **These files contain plaintext browsing history.** Keep them private. Session clearing does not delete them. To remove transferred data, close the browser, remove the exchange files in your private folder and exclude old exports from future merges.

To prepare a return ZIP, repeat the merge with --export followed by a new output filename ending in .zip. Import manually on the target device. The exported file contains just History.json with the latest timestamp per URL. Verify on a disposable profile before relying on it. Apple's importer and live iCloud Drive have not been tested. A ZIP with multiple profiles requires selecting the profile's individual history JSON separately. The file limit is 32 MiB per history input and the merged list is limited to 100,000 URLs.

A selected device file such as s2-win-desk.tsv may also be passed in place of a ZIP to prepare a return import. The folder and inputs must be dedicated to a single profile. Avoid storing these files in Git.

### Testing iCloud Drive before signing the companion

The [transport drill](tools/DRIVE-TEST.md) checks only synthetic files. It never searches for iCloud or opens a browser profile.

### Windows build and offline checks

See [START-HERE](START-HERE.txt) for shortcuts and profile details. A local x64 Release build linked against the Lumen WebKit SDK. The Windows browser ran on an isolated desktop with synthetic profiles. Navigation, JavaScript, local storage, HTTPS, muted H.264 and an embedded YouTube player were exercised. Muted YouTube playback, tab closing and history markers were verified with isolated profiles. NVIDIA RTX Video Super Resolution and live iPhone delivery remain unverified. This is an unsigned development build.

With LLVM MinGW on PATH, CMake, Ninja, Python 3.13 and Node installed, run from the repository root in PowerShell. Use the [pinned Lumen SDK](https://github.com/Experimental1X/Lumen-webkit/releases/tag/webkit-sdk-7c3fb01227f0) archive webkit-sdk-win-x64.zip in the parent folder.

On first configure, CMake retrieves the WebView2 SDK files from the official Microsoft.Web.WebView2 NuGet package. For an offline build, run the following restore step while online and retain the generated third_party/WebView2 directory. The script verifies SHA-256 digests for the header, loader and license.

~~~powershell
py -3.13 -B tools/restore_webview2.py
$archive = '../webkit-sdk-win-x64.zip'
if ((Get-FileHash $archive).Hash -ne '8393a203685d741e7b0797d364073d2cd2ddb27915292592e4790409b3c75cdd') { throw 'Unexpected SDK' }
Expand-Archive $archive ../sdk
$env:CC='clang'
$env:CXX='clang++'
cmake -S . -B ../build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DWEBKIT_SDK_DIR=$((Resolve-Path ../sdk).Path)" -DCHRONOS_COPY_RUNTIME=OFF -DCMAKE_RC_COMPILER=windres
cmake --build ../build --parallel 1
py -3.13 -B tools/check_windows.py
py -3.13 -B tools/package_windows.py $archive '../build/Safari 2.0.exe' ../Safari-2.0-Windows-x64.zip
~~~

The offline suite uses synthetic data without running WebKit. The packaging check compares the browser and runtime files byte for byte and validates the ZIP. Keep experimental binaries private.

See [Takayuushi's original Chronos Compass documentation](https://github.com/Takayuushi/Safari-Windows) for the upstream project and its contributors.
