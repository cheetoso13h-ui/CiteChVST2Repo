import sys,tempfile,subprocess,unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from core import Chord,midi_bytes,read_midi
class WorkerTest(unittest.TestCase):
 def test_worker_midi(self):
    root=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as d:
      d=Path(d);src=d/'test song.mid';out=d/'test output'
      src.write_bytes(midi_bytes([Chord(0,2,'Am/E',9,40,[40,57,60,64],1),Chord(2,4,'G',7,43,[43,55,59,62],1)],120,duration=4))
      subprocess.run([sys.executable,str(root/'worker.py'),'--source',str(src),'--out',str(out)],check=True)
      self.assertEqual((out/'done.txt').read_text(),'OK')
      rows=(out/'ui.tsv').read_text().splitlines();self.assertTrue(any(x.startswith('CHORD\t') for x in rows))
      for mode in ('detected','standard'):
        p=out/mode/'01_Full_Arrangement.mid';self.assertTrue(p.exists());self.assertTrue(read_midi(p)[0])
      for row in rows:
        if row.startswith('SECTION\t'):self.assertTrue((out/'detected'/row.split('\t')[-1]).exists())
if __name__=='__main__':unittest.main()
