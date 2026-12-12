"""Opt-in iCloud Drive transport drill. Never reads a profile or searches iCloud."""
import argparse
from pathlib import Path
import hashlib, json, secrets, sys, time, zipfile

DEVICES=('phone-a','phone-b','tablet')
def digest(b):
    return hashlib.sha256(b).hexdigest()

def stage(root):
    if not root.is_dir() or root.is_symlink():
        raise ValueError('Choose a dedicated existing test folder')
    tag=secrets.token_hex(6)
    run=root/('Safari2-Test-'+tag)
    run.mkdir()
    checks={}
    for label in DEVICES:
        sample=(f'Safari 2.0 iCloud Drive test {tag}\n'
                f'Device label: {label}\n'
                f'Duplicate this file and rename the copy return-{label}.txt\n'
                'This contains no browsing history.\n').encode()
        (run/f'send-{label}.txt').write_bytes(sample)
        checks[label]=digest(sample)
    metadata=dict(browser_name='Safari 2.0',browser_version='2.0',schema_version=1,
                  data_type='history',export_time_usec=time.time_ns()//1000)
    history=[dict(title='Safari 2.0 test '+label,url=f'https://example.org/?s2={tag}-{label}',
                  time_usec=metadata['export_time_usec']-n*1000000)
             for n,label in enumerate(DEVICES,1)]
    with zipfile.ZipFile(run/'Synthetic-History.zip','x',compression=zipfile.ZIP_DEFLATED) as z:
        z.writestr('History.json',json.dumps(dict(metadata=metadata,history=history)))
    (run/'checks.json').write_text(json.dumps(checks),encoding='ascii')
    return run

def results(root):
    config=root/'checks.json'
    if config.is_symlink() or not config.is_file() or config.stat().st_size>2048:
        raise ValueError('Invalid check file')
    expected=json.loads(config.read_bytes())
    status={}
    for label in DEVICES:
        path=root/f'return-{label}.txt'
        if path.is_symlink() or not path.is_file(): status[label]='waiting'
        elif path.stat().st_size>1024: status[label]='mismatch'
        elif digest(path.read_bytes())==expected[label]: status[label]='matched'
        else: status[label]='mismatch'
    return status

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('action',choices=['stage','check'])
    p.add_argument('folder',type=Path)
    a=p.parse_args()
    try:
        if a.action=='stage': print('Prepared',stage(a.folder).name)
        else:
            status=results(a.folder)
            for device,outcome in status.items(): print(device,outcome)
            print('Checks file contents only. Device identity and Safari sync are not verified.')
            sys.exit(0 if all(v=='matched' for v in status.values()) else 2)
    except (OSError,ValueError,KeyError,TypeError):
        sys.exit('Check that the designated test folder is local and available.')
