from pathlib import Path
import tempfile,subprocess,sys
with tempfile.TemporaryDirectory(dir=Path.cwd().parent) as d:
    root=Path(d)
    (root/".synthetic-test").touch()
    r=subprocess.run([sys.argv[1],str(root)],capture_output=True,text=True,creationflags=subprocess.CREATE_NO_WINDOW|subprocess.BELOW_NORMAL_PRIORITY_CLASS)
    print(r.stdout,end=""); sys.exit(r.returncode)

