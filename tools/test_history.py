from unittest.mock import patch
import history
import unittest, tempfile, json, zipfile
from pathlib import Path
from history import exchange, merge, document
class History(unittest.TestCase):
    def setUp(self):
        d=tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.root=Path(d.name)
        self.a=self.root/'iphone.zip'
        self.b=self.root/'ipad.json'
        def data(rows):
            return json.dumps(dict(metadata=dict(data_type='history'),history=[
                dict(url=u,time_usec=t) for u,t in rows]))
        with zipfile.ZipFile(self.a,'w') as z:
            z.writestr('Safari/History.json',data([('https://example.org/',1),('https://a.test/',3)]))
            z.writestr('Passwords.csv','unrelated')
        self.b.write_text(data([('https://example.org/',5),('file:///x',6),('https://x:y@a.test/',7),
                                ('https://b.test/\n',8),('https://c.test/',False)]))
        self.log=self.root/'windows.tsv'
        self.log.write_text('4\thttps://windows.test/\n')
    def test_merge(self):
        rows=merge([self.a,self.b],self.log)
        self.assertEqual(rows,[('https://example.org/',5),('https://windows.test/',4),('https://a.test/',3)])
        self.assertEqual(rows,merge([self.b,self.a,self.b],self.log))
    def test_roundtrip(self):
        dest=self.root/'out.zip'
        self.assertEqual(exchange(self.root,[self.a,self.b],dest),3)
        self.assertEqual(merge([dest],self.log),merge([self.a,self.b],self.log))
        self.assertEqual((self.root/'visited.tsv').read_text().splitlines()[0],'5\thttps://example.org/')
        with zipfile.ZipFile(dest) as f: self.assertEqual(f.namelist(),['History.json'])
        with self.assertRaises(FileExistsError): exchange(self.root,[self.a,self.b],dest)
    def test_bad_input(self):
        exchange(self.root,[self.a])
        before=(self.root/'visited.tsv').read_bytes()
        self.b.write_text('{')
        with self.assertRaises(ValueError): exchange(self.root,[self.b])
        self.assertEqual(before,(self.root/'visited.tsv').read_bytes())
    def test_return(self):
        feed=self.root/'s2-win-desk.tsv'
        feed.write_bytes(b'20\thttps://desktop.example/\n21\thttps://incomplete')
        archive=self.root/'export.zip'
        self.assertEqual(exchange(self.root,[feed,self.a],archive),4)
        self.assertEqual(document(archive)[0],dict(url='https://desktop.example/',time_usec=20))
        self.assertNotIn('incomplete',str(document(archive)))
    def test_profiles(self):
        with zipfile.ZipFile(self.a,'a') as z: z.writestr('Other/History.json','{}')
        with self.assertRaises(ValueError): document(self.a)
    def test_incremental(self):
        target=self.root/'visited.tsv'
        exchange(self.root,[self.a],merge_existing=True)
        self.assertEqual(exchange(self.root,[self.b],merge_existing=True),3)
        before=target.read_bytes()
        exchange(self.root,[self.a],merge_existing=True)
        self.assertEqual(target.read_bytes(),before)
        self.assertEqual(merge([target],self.log),merge([self.a,self.b],self.log))
        self.assertEqual(exchange(self.root,[self.b]),2)
        self.assertNotIn(b'a.test/',target.read_bytes())
    def test_failed_export_preserves_snapshot(self):
        exchange(self.root,[self.a])
        before={p:p.read_bytes() for p in self.root.iterdir()}
        for dest,error in [(self.a,FileExistsError),(self.root/'missing'/'x.zip',OSError),
                           (self.root/'visited.tsv',ValueError)]:
            with self.assertRaises(error): exchange(self.root,[self.b],dest)
        for operation in ('history.os.replace','history.zipfile.ZipFile.writestr'):
            with patch(operation,side_effect=OSError),self.assertRaises(OSError):
                exchange(self.root,[self.b],self.root/'new.zip')
        self.assertEqual(before,{p:p.read_bytes() for p in self.root.iterdir()})
    def test_oversized_return(self):
        with patch('history.LIMIT',150), self.assertRaisesRegex(ValueError,'Export too large'):
            exchange(self.root,[self.log],self.root/'out.zip')
        self.assertFalse((self.root/'visited.tsv').exists())
        self.assertFalse((self.root/'out.zip').exists())
    def test_torn_line(self):
        self.log.write_bytes(b'1\thttps://ok.test/\r\n2\thttps://partial.test/\r')
        self.assertEqual(merge([],self.log),[('https://ok.test/',1)])
    def test_duplicate_work(self):
        self.log.write_bytes(b'5\thttps://ok.test/\n'*100)
        with patch('history.valid',wraps=history.valid) as validate:
            self.assertEqual(merge([],self.log),[('https://ok.test/',5)])
            self.assertEqual(validate.call_count,1)
if __name__=='__main__': unittest.main()
