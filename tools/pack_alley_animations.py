#!/usr/bin/env python3
"""Generate/check immutable companion metadata; all authored frames are retained."""
from pathlib import Path
import argparse,json
ROOT=Path(__file__).resolve().parents[1]
def main():
 ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--check',action='store_true');args=ap.parse_args()
 data=json.loads((ROOT/'assets/art-packs/alleycat/animations.json').read_text());assert data['format']==1
 clips=data['clips'];assert len(clips)==29
 frames=[];rows=[]
 for c in clips:
  n=len(c['frames']);assert 0<n<=8
  rows.append('    {%s,%s,%d,frames+%d},'%('true' if c['enabled'] else 'false','true' if c['loop'] else 'false',n,len(frames)))
  for f in c['frames']:
   assert len(f)==12 and all(0<=v<=255 for v in f[:4]) and 0<=f[4]<=65535 and all(-128<=v<=127 for v in f[5:7]) and all(v in (0,1) for v in f[7:])
   frames.append('    {'+','.join(map(str,f))+'},')
 block='struct Animation { bool enabled, loop; uint8_t count; const Frame* frames; };\ninline const Frame frames[]={\n'+'\n'.join(frames)+'\n};\ninline const Animation clips[ClipCount]={\n'+'\n'.join(rows)+'\n};\n'
 p=ROOT/'src/alley/developer_animations.h';s=p.read_text();a=s.index('struct Animation {');b=s.index('inline const Animation&');out=s[:a]+block+s[b:]
 if args.check:assert out==s,'stale animation metadata; run pack_alley_animations.py'
 else:p.write_text(out)
 print(f'{len(clips)} companion animations; {len(frames)} authored frames unchanged')
if __name__=='__main__':main()
