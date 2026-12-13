"""Package a private Windows test build from the pinned Lumen SDK."""
from pathlib import Path, PurePosixPath
import hashlib
import sys
import zipfile

sdk, exe, output = map(Path, sys.argv[1:])
digest = '8393a203685d741e7b0797d364073d2cd2ddb27915292592e4790409b3c75cdd'
def check(condition, message):
    if not condition:
        raise ValueError(message)

check(hashlib.sha256(sdk.read_bytes()).hexdigest() == digest, 'Unexpected SDK')
root = 'Safari 2.0/'
helpers = {'WebKitGPUProcess.exe', 'WebKitWebProcess.exe', 'WebKitNetworkProcess.exe'}
with zipfile.ZipFile(sdk) as source, zipfile.ZipFile(output, 'w', zipfile.ZIP_DEFLATED, compresslevel=3) as bundle:
    for file in source.namelist():
        if not file.startswith('runtime/') or file.endswith('/'):
            continue
        name = file.removeprefix('runtime/')
        check('..' not in PurePosixPath(name).parts and not name.startswith('/') and
              '\\' not in name and ':' not in name, 'Invalid runtime path')
        if name in helpers or name.endswith('.dll') or name.startswith('WebKit.resources/'):
            bundle.writestr(root + name, source.read(file))
    bundle.write(exe, root + 'Safari 2.0.exe')
    loader = exe.parent / 'WebView2Loader.dll'
    check(hashlib.sha256(loader.read_bytes()).hexdigest() == '462b36fd1be6ca9f7563466a89e57c41ef4a4def3e0a84fa885d203aea4a3aaf','Unexpected WebView2 loader')
    for media in (loader,exe.parent/'WebView2-LICENSE.txt'):
        bundle.write(media,root+media.name)
    for path in map(Path, ['resources/app.ico', 'resources/app-dark.ico', 'START-HERE.txt', 'Safari-2-Shortcuts.txt']):
        bundle.write(path, root + path.name)
with zipfile.ZipFile(output) as bundle:
    names = [s.removeprefix(root) for s in bundle.namelist()]
    check(len(set(s.lower() for s in names)) == len(names), 'Duplicate entries')
    check({s for s in names if s.lower().endswith('.exe')} == helpers | {'Safari 2.0.exe'}, 'Unexpected executable list')
    check('WebKit2.dll' in names and sum(s.startswith('WebKit.resources/') for s in names) == 1226, 'Incomplete engine')
    check(bundle.testzip() is None and bundle.read(root+'Safari 2.0.exe') == exe.read_bytes(), 'Verification failed')
    with zipfile.ZipFile(sdk) as source:
        for name in source.namelist():
            if name.startswith('runtime/') and Path(name).name not in helpers and name.endswith('.exe'):
                continue
            if name.startswith('runtime/') and not name.endswith('/'):
                check(bundle.read(root + name[8:]) == source.read(name), 'Runtime mismatch ' + name)
    print(len(names), 'files verified')
print(hashlib.sha256(output.read_bytes()).hexdigest(), output.name)
