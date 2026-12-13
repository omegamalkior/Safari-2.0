from pathlib import Path
import subprocess as sp, tempfile, sys
def run(*args):
    result=sp.run(args,capture_output=True,creationflags=sp.CREATE_NO_WINDOW | sp.BELOW_NORMAL_PRIORITY_CLASS)
    sys.stdout.buffer.write(result.stdout)
    sys.stderr.buffer.write(result.stderr)
    result.check_returncode()
with tempfile.TemporaryDirectory() as tmp:
    for test in ('history','probe'):
        run(sys.executable,'-B','tools/test_'+test+'.py')
    icon=Path(tmp)/'app.o'
    run('windres','-I','resources','resources/browser.rc','-O','coff','-o',icon)
    for test in ('drive','exchange','replication','merge','closed_visit','icon','appearance','profile'):
        print('Testing',test,flush=True)
        exe=Path(tmp)/(test+'.exe')
        flags=['-std=c++20','-static','-DNOMINMAX']
        if test in ('profile','appearance','closed_visit'):
            flags+=['-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0A00','-DWINVER=0x0A00']
        if test in ('icon','appearance'):
            flags.append(icon)
        if test=='closed_visit': flags.append('src/util.cpp')
        if test=='profile':
            flags+=['src/util.cpp','src/downloads.cpp']
        run('clang++',*flags,'tools/test_'+test+'.cpp','-o',exe,'-lshell32','-lgdiplus','-luser32','-lgdi32','-lole32','-ladvapi32','-luuid')
        if test=='closed_visit':
            run('node','tools/test_closed_visit.mjs',exe)
        elif test=='drive':
            run('node','tools/test_drive.mjs',exe)
        elif test in ('profile','replication','exchange'):
            run(sys.executable,'-B','tools/test_native.py' if test=='exchange' else 'tools/test_replication.py',exe)
        else:
            run(exe)
