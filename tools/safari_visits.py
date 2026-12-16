"""Receive opt-in iOS Safari companion events. No ZIP, open-tab or profile scanning."""
from contextlib import closing
import hashlib
import io
import os
from pathlib import Path
import re
import sqlite3
import tempfile
import time
from urllib.parse import urlsplit

AUTOMATIC_ONLY = True
LIMIT = 32 * 1024 * 1024
INPUT_LIMIT = 4 * LIMIT
BLOCK = 1024 * 1024
NAME = re.compile(r's2-ios-([0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12})\.tsv', re.ASCII | re.I)


# The comment belongs to exactly one complete row. Readers that only know
# timestamp + URL can still consume that row and ignore the metadata.
EVENT_ID = re.compile(rb'#s2-id\t([0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12})', re.I)


def receive_rows(file, writer, upper, due):
    # Never allocate a whole malformed line or publish an unfinished tail.
    pending = None
    remaining = INPUT_LIMIT
    while remaining:
        identity, pending = pending, None
        row = file.readline(min(8220, remaining))
        if not row:
            break
        remaining -= len(row)
        if not row.endswith(b'\n'):
            while remaining and row and not row.endswith(b'\n'):
                row = file.readline(min(BLOCK, remaining))
                remaining -= len(row)
            continue
        row = row[:-1].removesuffix(b'\r')
        if row.startswith(b'#s2-id'):
            marker = EVENT_ID.fullmatch(row)
            if marker:
                pending = marker[1].decode('ascii').lower()
            continue
        stamp, sep, raw = row.partition(b'\t')
        if not sep or not stamp.isdigit() or len(stamp) > 18 or len(raw) > 8192:
            continue
        t = int(stamp)
        if t <= 0 or not raw.startswith((b'http://', b'https://')):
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
        if t > upper:
            due[0] = min(due[0], t)
            continue
        # The archive key is (writer, timestamp, URL). Scope the identity
        # to its device and keep bare legacy rows on the original key.
        yield (writer + '/' + identity if identity else writer), t, url


def ingest(db, path, upper):
    writer = NAME.fullmatch(path.name)[1].lower()
    with path.open('rb') as source:
        before = os.fstat(source.fileno())
        size = before.st_size
        if size > INPUT_LIMIT:
            raise ValueError()
        previous = db.execute('SELECT digest FROM seen WHERE writer=?', (writer,)).fetchone()
        saved = previous[0] if previous else b''
        prior_size = int.from_bytes(saved[40:], 'big') if len(saved) == 48 else 0
        prior_due = int.from_bytes(saved[32:40], 'big') if len(saved) in (40, 48) else 0
        digest = hashlib.sha256()
        total = offset = 0
        first = b''
        while total < size:
            block = source.read(min(BLOCK, size - total))
            if not block:
                raise ValueError()
            if size <= BLOCK:
                first = block
            # Only skip a complete prefix verified byte-for-byte by SHA-256.
            # A pending future visit must be revisited when its cutoff arrives.
            if total < prior_size < size and prior_size <= total + len(block) and upper < prior_due:
                cut = prior_size - total
                digest.update(memoryview(block)[:cut])
                if block[cut - 1] == 10 and digest.digest() == saved[:32]:
                    offset = prior_size
                digest.update(memoryview(block)[cut:])
            else:
                digest.update(block)
            total += len(block)
        if source.read(1):
            raise ValueError()
        fingerprint = digest.digest()
        if len(saved) in (40, 48) and saved[:32] == fingerprint and upper < prior_due:
            return
        stream = io.BytesIO(first) if len(first) == size else source
        # A bare row could complete a previous ID line. Require a fresh
        # marker at the boundary, otherwise replay from the beginning.
        if offset:
            stream.seek(offset)
            if stream.read(7) != b'#s2-id\t':
                offset = 0
        stream.seek(offset)
        due = [prior_due if offset else 2**63 - 1]
        with db:
            db.executemany('INSERT OR IGNORE INTO events VALUES(?,?,?)',
                           receive_rows(stream, writer, upper, due))
            after = os.fstat(source.fileno())
            if after.st_size != size or after.st_mtime_ns != before.st_mtime_ns:
                raise ValueError()
            db.execute('INSERT OR REPLACE INTO seen VALUES(?,?)',
                       (writer, fingerprint + due[0].to_bytes(8, 'big') + size.to_bytes(8, 'big')))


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
                if path.is_symlink() or not path.is_file():
                    raise ValueError()
                ingest(db, path, upper)
            except (OSError, ValueError):
                warn('Skipped an unavailable or oversized Safari device file. Will retry.')
        try:
            publish(base, db)
        except OSError:
            warn('Safari sidebar unavailable. Will retry.')
        return db.execute("SELECT t,url,'',0,0,0 FROM events ORDER BY t,url").fetchall()
