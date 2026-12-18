"""Non-audio-thread analysis worker for the VST2 editor."""
import argparse, csv, traceback
from pathlib import Path
from core import analyse_audio,analyse_midi,export_result
def main():
 p=argparse.ArgumentParser()
 p.add_argument('--source',required=True);p.add_argument('--out',required=True)
 p.add_argument('--bpm',type=float);p.add_argument('--offset',type=float)
 p.add_argument('--meter',type=int,default=4);p.add_argument('--subdivision',type=int,default=2)
 p.add_argument('--harmonic');p.add_argument('--bass');p.add_argument('--drums')
 a=p.parse_args();out=Path(a.out);out.mkdir(parents=True,exist_ok=True)
 def progress(msg,val):
  (out/'progress.tmp').write_text(f'{val:.4f}\t{msg}',encoding='utf-8')
  try:(out/'progress.tmp').replace(out/'progress.txt')
  except OSError:pass # status file can briefly be open in a Windows UI
 try:
  r=analyse_midi(a.source,a.bpm,a.offset,a.meter,a.subdivision,progress) if Path(a.source).suffix.lower() in ('.mid','.midi') else analyse_audio(a.source,a.bass,a.drums,a.bpm,a.offset,a.meter,a.subdivision,progress,a.harmonic)
  for mode in ('detected','standard'):export_result(r,out/mode,mode)
  with (out/'ui.tsv').open('w',encoding='utf-8',newline='') as f:
   f.write(f'INFO\t{r.bpm}\t{r.duration}\t{r.key}\t{r.bpm_confidence}\n')
   f.write('WAVE\t'+'\t'.join(f'{v:.5f}' for v in r.waveform)+'\n')
   for c in r.chords:f.write(f'CHORD\t{c.start}\t{c.end}\t{c.name}\t{c.bass if c.bass is not None else -1}\t{c.confidence}\t{" / ".join(c.alternatives)}\n')
   for i,s in enumerate(r.sections,10):f.write(f'SECTION\t{s.start}\t{s.end}\t{s.pattern}\t{s.cycle_bars}\t{s.occurrences}\t{i:02d}_{s.pattern}_{s.cycle_bars}bars_x{s.occurrences}.mid\n')
  (out/'done.txt').write_text('OK',encoding='utf-8')
 except Exception:
  (out/'error.txt').write_text(traceback.format_exc(),encoding='utf-8')
  raise
if __name__=='__main__':main()
