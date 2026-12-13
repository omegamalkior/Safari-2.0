from pathlib import Path
import tempfile,subprocess,json,sys
from history import exchange,document
with tempfile.TemporaryDirectory(dir=Path.cwd().parent) as d:
    root=Path(d)
    (root/".synthetic-test").touch()
    a=root/'phone.json'
    a.write_text(json.dumps(dict(metadata=dict(data_type='history'),history=[dict(url='https://phone.test/',time_usec=123)])))
    assert exchange(root,[a])==1
    result=subprocess.run([sys.argv[1],str(root)],capture_output=True,creationflags=subprocess.CREATE_NO_WINDOW|subprocess.BELOW_NORMAL_PRIORITY_CLASS)
    assert result.returncode==0, (result.returncode,result.stdout[:80])
    assert exchange(root,[a],root/'out.zip')==2
    assert {i['url'] for i in document(root/'out.zip')}=={'https://phone.test/','https://desktop.test/'}
    print('PASS JSON -> Windows native reader and opt-in writer -> merged ZIP')
