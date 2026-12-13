"""Restore just the verified Microsoft WebView2 SDK files used by Safari 2.0."""
from hashlib import sha256
from io import BytesIO
from pathlib import Path
from urllib.request import urlopen
from zipfile import ZipFile

VERSION = '1.0.2903.40'
URL = (f'https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/{VERSION}/'
       f'microsoft.web.webview2.{VERSION}.nupkg')
FILES = {
    'build/native/include/WebView2.h': '8d298691104964129bd6bd8fc3119608607d794135752dc02217f72f7bddedb1',
    'build/native/x64/WebView2Loader.dll': '462b36fd1be6ca9f7563466a89e57c41ef4a4def3e0a84fa885d203aea4a3aaf',
    'LICENSE.txt': '0af8f1b807512aae39c2ac1aa4d0cae65cabecb6fd554b8439a5162a0d6eca55',
}

def restore(folder):
    missing = {}
    for member, digest in FILES.items():
        path = folder / Path(member).name
        if not path.exists():
            missing[member] = path
        elif sha256(path.read_bytes()).hexdigest() != digest:
            raise ValueError(f'Unexpected SDK file at {path}')
    if not missing:
        return
    with urlopen(URL, timeout=60) as response:
        package = response.read(25_000_000)
    with ZipFile(BytesIO(package)) as archive:
        data = {name: archive.read(name) for name in missing}
    for name, content in data.items():
        if sha256(content).hexdigest() != FILES[name]:
            raise ValueError(f'Unexpected package content for {name}')
    folder.mkdir(parents=True, exist_ok=True)
    for name, path in missing.items():
        with path.open('xb') as stream:
            stream.write(data[name])

if __name__ == '__main__':
    restore(Path(__file__).resolve().parents[1] / 'third_party/WebView2')
