import os,sys,runpy,tempfile,uuid,time
from pathlib import Path
source=Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(dir=Path(__file__).resolve().parent) as d:
 for k in ('USERPROFILE','LOCALAPPDATA','APPDATA','TEMP','TMP'): os.environ[k]=d
 a=runpy.run_path(str(source))
 read=a['read']
 notes=[]
 base=Path(d)/'Programs/Safari 2.0/AppData/Local/SafariTwo/AppleHistory'
 inbox=Path(d)/'iCloudDrive/Safari 2.0/Visits'
 inbox.mkdir(parents=True)
 base.mkdir(parents=True)
 gate=base/'automatic-source.txt'
 dest=base/'Visits/s2-automatic.tsv'
 p,q=[inbox/f's2-ios-{uuid.uuid4()}.tsv' for _ in range(2)]
 t=time.time_ns()//1000-50000000
 event=f'{t}\thttps://www.apple.com/\n'.encode()
 p.write_bytes(event*2+event[:-1].replace(b'apple',b'peach'))
 q.write_bytes(event)
 (inbox/'s2-windows.tsv').write_bytes(event.replace(b'apple',b'wrong'))
 (inbox/'History.zip').write_bytes(b'ignored')
 gate.write_text(str(inbox))
 if not a.get('AUTOMATIC_ONLY'): print('baseline automatic CLI gate = 0');sys.exit()
 gate.unlink()
 assert read(notes.append)==[] and not dest.exists()
 gate.write_text(str(inbox))
 def check(count,unique):
  rows=read(notes.append)
  assert len(rows)==count and (t,'https://www.apple.com/','',0,0,0) in rows
  assert len(dest.read_bytes().splitlines())==unique
 check(2,1)
 m=dest.stat().st_mtime_ns
 check(2,1)
 assert dest.stat().st_mtime_ns==m
 with p.open('ab') as f:f.write(b'\n1\thttps://a:b@test.com/\n2\thttps://bad/\xff\n3\tfile:///bad\n')
 check(3,2)
 st=q.stat()
 q.write_bytes(event.replace(b'apple',b'berry'))
 os.utime(q,ns=(st.st_atime_ns,st.st_mtime_ns))
 check(4,3)
 with q.open('ab') as f:f.write(f'{t-1}\thttps://www.apple.com/\n'.encode())
 check(5,3)
 assert event in dest.read_bytes()
 with dest.open('rb') as hold:
  with q.open('ab') as f:f.write(event.replace(b'apple',b'lemon'))
  check(6,3)
 check(6,4)
 inbox.rename(inbox.with_name('offline'))
 check(6,4)
 gate.unlink()
 assert read(notes.append)==[]
 print('PASS gated, two writers, timestamp, replay, partial, same metadata, late visit, locked retry, offline, revoke',notes)
