from pathlib import Path
import tempfile,subprocess,sys
with tempfile.TemporaryDirectory(dir=Path.cwd().parent) as d:
    root=Path(d)
    (root/".synthetic-test").touch()
    r=subprocess.run([sys.argv[1],str(root)],capture_output=True,text=True,creationflags=subprocess.CREATE_NO_WINDOW|subprocess.BELOW_NORMAL_PRIORITY_CLASS)
    print(r.stdout,end="")
    if not r.returncode and 'Safari JSON written' in r.stdout:
        from history import document
        files=list(root.glob('Safari2-History-*/History.json'))
        assert len(files)==2
        for file in files:
            rows=document(file)
            assert len(rows)==1 and rows[0]['url']=='https://example.org/?safari2=synthetic'
            assert rows[0]['title']=='Safari 2.0 \u2014 "Test" \u6771\u4eac'
            assert type(rows[0]['time_usec']) is int and rows[0]['time_usec']>0
        assert document(files[0])==document(files[1])
        print('PASS Safari format round trip and UTF-8')
    sys.exit(r.returncode)

