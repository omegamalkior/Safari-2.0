"""Isolated replay after clock skew, delayed devices and large histories."""
import os
from pathlib import Path
import runpy
import sys
import tempfile
from unittest.mock import patch
from uuid import uuid4

module = runpy.run_path(str(Path(sys.argv[1]).resolve()))
with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, LOCALAPPDATA=tmp):
    base = Path(tmp)/'Programs/Safari 2.0/AppData/Local/SafariTwo/AppleHistory'
    inbox = Path(tmp)/'Safari 2.0/Visits'
    base.mkdir(parents=True)
    inbox.mkdir(parents=True)
    (base/'automatic-source.txt').write_text(str(inbox))
    first, second = [inbox/f's2-ios-{uuid4()}.tsv' for _ in range(2)]
    now = 1790000000000000
    day = 86400000000
    def event(t):
        return f'{t}\thttps://closed.example/\n'.encode()
    def read(t):
        with patch('time.time_ns',return_value=t*1000):
            return [row[0] for row in module['read'](print)]
    first.write_bytes(event(now)+event(now+day+1)+event(now+day+2))
    assert read(now)==[now]
    second.write_bytes(event(now-1)*2)
    assert read(now)==[now-1,now]
    got=read(now+1)
    print('after first cutoff',len(got))
    got2=read(now+2)
    print('after second cutoff',len(got2))
    with second.open('wb') as f:
        f.write(event(now-1))
        f.write(b'x'*(module['LIMIT']-f.tell()-1)+b'\n')
        f.write(event(now-2))
    got3=read(now+2)
    print('after file boundary',len(got3))
    expected=[now-2,now-1,now,now+day+1,now+day+2]
    assert got==expected[1:-1] and got2==expected[1:] and got3==expected
    assert read(now+3)==expected
    print('PASS clock catchup, late arrival, replay, oversized line and size boundary')
