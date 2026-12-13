"""Receive opt-in iOS Safari companion events. No ZIP, open-tab or profile scanning."""
from contextlib import closing
import hashlib
import os
from pathlib import Path
import re
import sqlite3
import tempfile
import time
from urllib.parse import urlsplit

AUTOMATIC_ONLY = True
LIMIT = 32 * 1024 * 1024
NAME = re.compile(r's2-ios-([0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12})\.tsv', re.ASCII | re.I)


def receive_rows(data, writer, upper):
    start = 0
    while (end := data.find(b'\n', start)) != -1:
        row = data[start:end].removesuffix(b'\r')
        start = end + 1
        stamp, sep, raw = row.partition(b'\t')
        if not sep or not stamp.isdigit() or len(stamp) > 18 or len(raw) > 8192:
            continue
        t = int(stamp)
        if not 0 < t <= upper or not raw.startswith((b'http://', b'https://')):
            continue
        if re.search(rb'[\x00-\x20\x7f\\]', raw):
            continue
        try:
            url = raw.decode('utf8')
            parts = urlsplit(url)
            if not parts.hostname or parts.username is not None or parts.port == 0:
                continue
        except ValueError:
            continue
        yield writer, t, url


def publish(base, db):
    """Sidebar uses the latest visit per URL. The archive keeps every distinct event."""
    folder = base / 'Visits'
    folder.mkdir(exist_ok=True)
    dest = folder / 's2-automatic.tsv'
    payload = bytearray()
    for url, t in db.execute('SELECT url, MAX(t) FROM events GROUP BY url ORDER BY MAX(t) DESC, url LIMIT 100000'):
        row = f'{t}\t{url}\n'.encode()
        if len(payload) + len(row) > LIMIT:
            break
        payload.extend(row)
    if not payload or (dest.exists() and dest.stat().st_size == len(payload) and dest.read_bytes() == payload):
        return
    temp = tempfile.NamedTemporaryFile(dir=folder, delete=False)
    try:
        with temp:
            temp.write(payload)
        os.replace(temp.name, dest)
    finally:
        Path(temp.name).unlink(missing_ok=True)


def read(warn):
    local = Path(os.environ['LOCALAPPDATA'])
    if not local.is_absolute():
        return []
    base = local / 'Programs/Safari 2.0/AppData/Local/SafariTwo/AppleHistory'
    gate = base / 'automatic-source.txt'
    if not gate.is_file() or gate.is_symlink() or gate.stat().st_size > 65536:
        return []
    # This opt-in is local to the verified installation. Never guess another source.
    inbox = Path(gate.read_text('utf-8-sig').strip())
    if not inbox.is_absolute() or inbox.name.casefold() != 'visits' or inbox.parent.name.casefold() != 'safari 2.0':
        warn('Safari companion folder configuration invalid.')
        return []
    try:
        if inbox.is_symlink() or inbox.parent.is_symlink():
            return []
        paths = [p for p in inbox.iterdir() if NAME.fullmatch(p.name)]
    except OSError:
        warn('Safari companion offline. Retaining earlier events.')
        paths = []
    archive = base / 'automatic.sqlite'
    if not archive.exists() and not paths:
        return []
    with closing(sqlite3.connect(archive, timeout=3)) as db:
        db.execute('CREATE TABLE IF NOT EXISTS events(writer TEXT,t INTEGER,url TEXT,PRIMARY KEY(writer,t,url)) WITHOUT ROWID')
        db.execute('CREATE TABLE IF NOT EXISTS seen(writer TEXT PRIMARY KEY,digest BLOB)')
        upper = time.time_ns() // 1000 + 86400000000
        for path in paths:
            try:
                if path.is_symlink() or not path.is_file() or path.stat().st_size > LIMIT:
                    raise ValueError()
                with path.open('rb') as file:
                    data = file.read(LIMIT + 1)
                if len(data) > LIMIT:
                    raise ValueError()
                writer = NAME.fullmatch(path.name)[1].lower()
                digest = hashlib.sha256(data).digest()
                if db.execute('SELECT digest FROM seen WHERE writer=?', (writer,)).fetchone() == (digest,):
                    continue
                with db:
                    db.executemany('INSERT OR IGNORE INTO events VALUES(?,?,?)',receive_rows(data, writer, upper))
                    db.execute('INSERT OR REPLACE INTO seen VALUES(?,?)', (writer, digest))
            except (OSError, ValueError):
                warn('Skipped an unavailable or oversized Safari device file. Will retry.')
        try:
            publish(base, db)
        except OSError:
            warn('Safari sidebar unavailable. Will retry.')
        return db.execute("SELECT t,url,'',0,0,0 FROM events ORDER BY t,url").fetchall()
