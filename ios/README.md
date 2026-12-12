# Safari 2.0 History Companion

This is an experimental iOS and iPadOS project for the Windows fork. An optional Safari web extension passes completed HTTP(S) tab URLs to a native extension. Only the native extension writes visits, after opt-in. The companion displays up to 200 recent links while open. iCloud Drive transports files. No service operated by the fork is involved.

**Privacy**. Each record contains a timestamp and a full URL in readable text. This can include search terms, personal identifiers and private links. Only use a dedicated, unshared folder and a disposable test profile during evaluation. Never check real feeds into Git. The extension skips tabs marked private or missing an explicit non-private flag. Also leave the extension disabled in Private Browsing. Enable it only in one Safari profile per device. The prototype cannot isolate multiple enabled profiles on the same device. There is no automatic deletion propagation or app-level file encryption.

## Build prerequisites

Use Xcode and XcodeGen on macOS. Generate the project in this directory with xcodegen generate. Both targets require an Apple development team and provisioning for their shared App Group and iCloud Documents container. The names in project.yml, Shared.entitlements, VisitStore.swift and background.js are proposed identifiers. They have not been registered. If unavailable, replace them consistently for your team. Check the container and App Group on both targets and select a physical test device. The companion is for iOS 16 and later.

The Windows tests simulate Safari events and the shared folder. They do not validate Swift compilation, Apple provisioning, extension lifecycle, private-mode behavior on hardware, iCloud delivery or iOS import compatibility.

## Test on disposable profiles

1. Sign and install the companion on two test devices on the same iCloud account with iCloud Drive enabled. Launch it to create the Visits folder. Confirm the folder appears under Safari 2.0 in iCloud Drive. The container title can differ by account.
2. Enable the extension in Safari settings for the test profile. Leave private access off. In the companion enable Send Safari visits. A device receives a locally generated writer ID. Navigate to different harmless public test pages on each device. Check the status in the companion and verify the other device receives a link. A failed iOS write is reported. Optionally enable **Retry failed sends on this device** to keep up to 256 unsent visits in protected local App Group files excluded from backup. The foreground companion retries 16 per refresh using the original timestamps. Disable retries before changing iCloud accounts. Disabling retries or sending discards the local queue and leaves existing cloud files in place. A terminated extension can still lose a visit. A successful file write does not confirm cloud delivery. This Swift path still needs device testing.
3. Make the Visits folder available offline on Windows with iCloud for Windows. In the toolbar menu choose **Choose iCloud Drive Visits Folder**, select Visits and answer No to receive only. Alternatively, set SAFARI2_DRIVE_DIR in the process that launches the Windows build to the absolute path of that folder. No automatic account discovery is performed. Leave SAFARI2_DRIVE_WRITER unset to test receiving first.
4. For an explicit two-way test set SAFARI2_DRIVE_WRITER to a unique name such as desk1. Use a different name per computer, and only one Windows writer process per name. The environment settings apply to that launch. Keep the older SAFARI2_HISTORY_DIR unset unless also testing local history import.

~~~powershell
$env:SAFARI2_DRIVE_DIR = 'C:\Example\iCloudDrive\Safari 2.0\Visits'
$env:SAFARI2_DRIVE_WRITER = 'desk1'
& '.\Safari 2.0.exe'
~~~

5. Verify the sidebar updates without restarting. Test the visited color with a simple same-site page linking to the exact URL. Compare with an unrelated unvisited link. Open another page on Windows and look for it in the companion. Tap the link to open it. The companion refreshes on foreground, manual refresh and every 30 seconds while active. It does not write into Safari's native history database.
6. To test native iPhone import, close the Windows build, use an empty local folder and run this from the repository root. The ZIP is sensitive. Transfer it privately and use Safari's Import option on a disposable profile. No import is performed automatically.

~~~powershell
py -3.13 tools/history.py C:\Test\Local "$env:SAFARI2_DRIVE_DIR\s2-win-desk1.tsv" --export C:\Test\Return.zip
~~~

7. Disable sending on every device and remove the launch variables to stop sharing. Clearing a session does not remove files. Delete only your test files after all writers stop.

## Limits

Windows checks for changes every three seconds, subject to iCloud delivery. Every twentieth poll it rechecks unchanged files in case an identical timestamp and length hide a replacement. Newer timestamps take precedence. Partial lines wait for another update. Windows retries a bounded in-memory queue while running. Unsent visits can be lost on exit or beyond 512 pending entries. A warning in the History heading indicates a folder or write problem. The reader supports 64 files, 32 MiB per file, 32 MiB per poll and 100,000 distinct links. The iOS viewer uses the last 512 KiB and up to 500 complete rows per feed. No retention service runs. Closing the application stops polling. Older devices, unloaded cloud files, denied tab access and suspended extensions may cause gaps.

## Apple references

- [Safari extension messaging](https://developer.apple.com/documentation/safariservices/messaging-between-the-app-and-javascript-in-a-safari-web-extension)
- [iCloud Documents](https://developer.apple.com/library/archive/documentation/General/Conceptual/iCloudDesignGuide/Chapters/DesigningForDocumentsIniCloud.html)
- [Safari export format](https://developer.apple.com/documentation/safariservices/importing-data-exported-from-safari)
