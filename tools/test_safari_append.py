"""Exercise automatic ingestion with disposable, closed visits and interrupted appends."""
from pathlib import Path
import os
import runpy
import statistics
import sys
import tempfile
import time
from unittest.mock import patch
from uuid import UUID

adapter = runpy.run_path(str(Path(sys.argv[1]).resolve()))
now = 1790000000000000
day = 86400000000


def record(i, stamp):
    return f'#s2-id\t{UUID(int=i)}\n{stamp}\thttps://closed.example/{i}\n'.encode()


with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, LOCALAPPDATA=tmp):
    base = Path(tmp)/'Programs/Safari 2.0/AppData/Local/SafariTwo/AppleHistory'
    inbox = Path(tmp)/'Safari 2.0/Visits'
    base.mkdir(parents=True)
    inbox.mkdir(parents=True)
    (base/'automatic-source.txt').write_text(str(inbox))
    path = inbox/f's2-ios-{UUID(int=1)}.tsv'

    def read(n, clock=now):
        with patch('time.time_ns', return_value=clock*1000):
            rows = adapter['read'](print)
        assert len(rows) == n, (len(rows), n)
        return rows

    def append(data):
        with path.open('ab') as f:
            f.write(data)

    path.write_bytes(record(1, now+day+1))
    read(0)
    append(record(2, now))
    read(1)
    append(record(3, now))
    read(3, now+1)
    partial = record(4, now)
    head, tail = partial.split(b'\n', 1)
    append(head+b'\n')
    read(3)
    append(tail)
    read(4)
    append(partial + record(5, now)[:-3])
    read(4)
    append(b'\t\n' + record(5, now))
    read(5)
    path.write_bytes(path.read_bytes().replace(b'example/2', b'example/9') + record(6, now))
    read(7)
    path.write_bytes(b''.join(record(i, now) for i in range(100, 20100)))
    assert path.stat().st_size > 1048576
    read(20007)
    timings = []
    for i in range(5):
        append(record(20100+i, now-i))
        start = time.perf_counter()
        rows = read(20008+i)
        timings.append(round(1000*(time.perf_counter()-start)))
        assert (now-i, f'https://closed.example/{20100+i}', '', 0, 0, 0) in rows
    read(20012)
    print('PASS cutoff, partial, repair, changed prefix, late append. Full read ms',
          timings, 'median', statistics.median(timings))
