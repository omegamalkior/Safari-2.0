# Safari 2.0 trial using synthetic data

This is a small transport test, separate from the signed app. It does not read browser profiles, request credentials, or locate your iCloud account. No personal history is needed.

## Phase 1. Verify iCloud Drive file delivery

Use one dedicated, private iCloud Drive test folder. After signing in through Apple's own iCloud app, keep this folder downloaded on the PC. Apple describes [keeping files downloaded](https://support.apple.com/guide/icloud-windows/keep-files-downloaded-icw8531ad6b7/icloud).

1. Copy the prepared Safari2-Test folder from the kit into the dedicated folder, or create a fresh set by running the stage command below. Leave the originals in place.
2. In Files on the first iPhone, duplicate send-phone-a.txt in the same folder. Rename the copy return-phone-a.txt. For another phone use phone-b. For the iPad use tablet. Each device can be checked separately. Do not open or import the ZIP for this phase.
3. Once Windows receives the copies, run check on the Safari2-Test folder. The checker compares the bytes of just the expected files, reports matched, waiting or mismatch, and never prints the file contents. It does not verify who copied the files. Success is evidence of round-trip delivery only if each copy was made on the intended device.

Example PowerShell for a new trial, from the folder containing drive_probe.py, using Python 3.13. Replace both example paths with your trial folders. The stage command adds one uniquely named subfolder and never overwrites a prior trial.

~~~powershell
py -3.13 -B drive_probe.py stage "C:\Example\PrivateTest"
py -3.13 -B drive_probe.py check "C:\Example\PrivateTest\Safari2-Test-abcdefgh1234"
~~~

## Phase 2. Optional native import check

This is a separate manual test. Importing history changes the selected Safari profile and may propagate through iCloud. Use only a disposable profile and leave this phase unrun if one is unavailable. Synthetic-History.zip contains only History.json with three reserved example.org URLs. Local ZIP tests confirm its structure. Apple's importer has not been exercised. Use [Apple's iPhone import guide](https://support.apple.com/guide/iphone/iph63846804e/ios) and choose only history. Never send an export from a real profile.

## Phase 3. Companion and Windows integration

The signed iOS extension is required for recording future Safari events automatically. iCloud sign-in alone does not install or sign it. It must be provisioned on a Mac. The Windows browser also needs to be built and tested. The test folder from phase 1 is separate from the companion's Visits folder. Do not aim the history writer at the test folder.

The project cannot directly write to Apple's native iCloud Safari database. A Windows visit can appear in the companion. Automatic insertion into iPhone Safari history is unverified and unsupported by this prototype.
