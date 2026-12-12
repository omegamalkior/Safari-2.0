from pathlib import Path
from tempfile import TemporaryDirectory
import unittest, zipfile
from drive_probe import stage,results,DEVICES
from history import document

class Probe(unittest.TestCase):
    def test_readiness(self):
        with TemporaryDirectory(dir=Path.cwd().parent) as d:
            first=stage(Path(d))
            second=stage(Path(d))
            self.assertNotEqual(first,second)
            self.assertEqual(set(results(first).values()),{'waiting'})
            for label in DEVICES:
                (first/f'return-{label}.txt').write_bytes((first/f'send-{label}.txt').read_bytes())
            self.assertEqual(set(results(first).values()),{'matched'})
            for source in [second/'send-phone-a.txt', first/'send-tablet.txt']:
                (first/'return-phone-a.txt').write_bytes(source.read_bytes())
                self.assertEqual(results(first)['phone-a'],'mismatch')
            (first/'return-phone-a.txt').write_bytes(b'x'*2048)
            self.assertEqual(results(first)['phone-a'],'mismatch')
    def test_synthetic(self):
        with TemporaryDirectory(dir=Path.cwd().parent) as d:
            folder=stage(Path(d))
            path=folder/'Synthetic-History.zip'
            with zipfile.ZipFile(path) as z: self.assertEqual(z.namelist(),['History.json'])
            records=document(path)
            self.assertEqual(len(records),3)
            self.assertTrue(all(row['url'].startswith('https://example.org/?s2=') for row in records))
if __name__=='__main__': unittest.main()
