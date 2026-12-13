"""Offline Safari history exchange. Reads only explicit history exports."""
import argparse, json, os, re, tempfile, time, zipfile
from pathlib import Path
from urllib.parse import urlsplit

LIMIT = 32 * 1024 * 1024
def valid(url):
    if not isinstance(url, str) or len(url.encode()) > 8192 or re.search(r'[\x00-\x20\x7f\\]', url):
        return False
    try:
        p = urlsplit(url)
        return bool(url.startswith(('https://','http://')) and p.hostname and
                    p.username is None and (p.port is None or p.port > 0))
    except ValueError:
        return False

def document(path):
    if path.suffix.lower() == '.zip':
        with zipfile.ZipFile(path) as archive:
            matches = [e for e in archive.infolist()
                       if e.filename.split('/')[-1].lower() == 'history.json']
            if len(matches)!=1 or matches[0].file_size>LIMIT:
                raise ValueError('Choose exactly one profile by supplying its history JSON separately')
            data = archive.read(matches[0])
    else:
        if path.stat().st_size>LIMIT: raise ValueError('History file too large')
        data = path.read_bytes()
    d = json.loads(data)
    if d['metadata']['data_type']!='history' or not isinstance(d['history'],list):
        raise ValueError('Expected a Safari history export')
    return d['history']

def merge(paths, local):
    latest = {}
    cutoff = time.time_ns()//1000 + 86400000000
    def add(url, stamp):
        if (type(stamp) is int and isinstance(url,str) and
                latest.get(url,0) < stamp <= cutoff and valid(url)):
            latest[url]=stamp
    for path in paths:
        if path.suffix.lower()==".tsv": continue
        for item in document(path):
            add(item.get('url'),item.get('time_usec'))
    sources = [] if not local.exists() else [local]
    for path in paths:
        if path.suffix.lower()=='.tsv':
            sources.append(path)
    for source in sources:
        if source.is_symlink() or not source.is_file() or source.stat().st_size>LIMIT:
            raise ValueError('Invalid or oversized visit feed')
        with source.open(encoding='utf8',newline='\n') as stream:
            for line in stream:
                if not line.endswith('\n'): continue
                stamp, sep, url = line[:-1].removesuffix('\r').partition('\t')
                if sep and stamp.isascii() and stamp.isdigit() and len(stamp)<=18:
                    add(url,int(stamp))
    rows = sorted(latest.items(), key=lambda v:(-v[1],v[0]))
    if len(rows)>100000: raise ValueError('More than 100000 distinct URLs')
    return rows

def exchange(folder, paths, export=None, *, merge_existing=False):
    if not folder.is_dir() or not paths: raise ValueError('Provide a dedicated existing folder and history exports')
    target = folder/'visited.tsv'
    if export is not None and Path(export).suffix.lower() != '.zip':
        raise ValueError('Use a new .zip file for the export')
    sources = list(paths)
    if merge_existing and target.exists():
        sources.append(target)
    rows = merge(sources,folder/'windows.tsv')
    payload = ''.join(f'{t}\t{u}\n' for u,t in rows).encode()
    if len(payload)>LIMIT: raise ValueError('Visited list too large')
    if export:
        obj={'metadata':dict(browser_name='Safari 2.0',browser_version='2.0',data_type='history',
                             export_time_usec=time.time_ns()//1000,schema_version=1),
             'history':[dict(url=u,time_usec=t) for u,t in rows]}
        data=json.dumps(obj,ensure_ascii=False).encode()
        if len(data)>LIMIT: raise ValueError('Export too large')
    staged = tempfile.NamedTemporaryFile(dir=folder,delete=False)
    created = False
    try:
        with staged:
            staged.write(payload)
        if export:
            with Path(export).open('xb') as stream:
                created = True
                with zipfile.ZipFile(stream,'w',compression=zipfile.ZIP_DEFLATED) as out:
                    out.writestr('History.json',data)
        os.replace(staged.name,target)
    except Exception:
        if created: Path(export).unlink(missing_ok=True)
        raise
    finally:
        Path(staged.name).unlink(missing_ok=True)
    return len(rows)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path)
    p.add_argument('files',type=Path,nargs='+')
    p.add_argument('--export',type=Path)
    p.add_argument('--merge-existing',action='store_true',
                   help='Keep previous visits in this profile, including visits deleted on other devices')
    a=p.parse_args()
    try: print(exchange(a.folder,a.files,a.export,merge_existing=a.merge_existing),'distinct visits prepared')
    except (OSError,ValueError,KeyError,TypeError,AttributeError,RuntimeError,zipfile.BadZipFile):
        p.exit(1,'History exchange failed. Check input formats, file sizes and output permissions.\n')
