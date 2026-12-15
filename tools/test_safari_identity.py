"""Equal-time companion deliveries and interrupted appends, isolated from user data."""
import os
from pathlib import Path
import sys
import tempfile
import runpy
import uuid

adapter = runpy.run_path(str(Path(sys.argv[1]).resolve()))
with tempfile.TemporaryDirectory() as d:
    for key in ('LOCALAPPDATA','APPDATA','USERPROFILE','TEMP','TMP'):
        os.environ[key] = d
    base = Path(d)/'Programs/Safari 2.0/AppData/Local/SafariTwo/AppleHistory'
    src = Path(d)/'Safari 2.0/Visits'
    base.mkdir(parents=True)
    src.mkdir(parents=True)
    first, second = [src/f's2-ios-{uuid.uuid4()}.tsv' for _ in range(2)]
    t = 1765512345678000
    url = 'https://closed.example/'
    row = f'{t}\t{url}\n'.encode()
    a,b = [f'#s2-id\t{uuid.uuid4()}\n'.encode() for _ in range(2)]
    def read():
        return [(stamp,link) for stamp,link,*_ in adapter['read'](print)]
    first.write_bytes(a+row+b+row+a+row)
    assert not read()
    (base/'automatic-source.txt').write_text(str(src))
    initial = read()
    print('two events plus retry:',len(initial))
    assert initial == [(t,url)]*2
    second.write_bytes(a+row+b+row[:-1])
    assert read() == [(t,url)]*3
    second.write_bytes(b+row+a+row+b+row)
    assert read() == [(t,url)]*4
    first.write_bytes(b+row+a+row+row+row)
    assert read() == [(t,url)]*5
    assert read() == [(t,url)]*5
    assert (base/'Visits/s2-automatic.tsv').read_bytes() == row
    print('PASS retry, late device, partial, reorder, legacy replay, sidebar')
