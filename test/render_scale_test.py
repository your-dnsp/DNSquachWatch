"""Check authored coordinates still select exactly their original scale literal."""
from pathlib import Path
import re
root=Path(__file__).resolve().parents[1]
total=0
for p in (root/'src').glob('*.cpp'):
 s=p.read_text()
 for m in re.finditer(r'static const float (scaled\w*)_units\[\] = \{([^}]+)\}',s):
  name=m[1];values=[float(v.strip().removesuffix('f')) for v in m[2].split(',')]
  for r in re.finditer(re.escape(name)+r'\[(\d+)\] /\* \w+\(([-\d.f]+)\) \*/',s[m.end():s.index('\n}',m.end())]):
   assert values[int(r[1])]==float(r[2].removesuffix('f')),(p,r[0])
   total+=1
 # first proportional cache uses a short name
 if p.name=='theme.cpp':
  m=re.search(r'static const float units\[\] = \{([^}]+)\};\n    int scaledJunk',s)
  if m:
   values=[float(v.strip().removesuffix('f')) for v in m[1].split(',')]
   for r in re.finditer(r'scaledJunk\[(\d+)\] /\* P\(([-\d.f]+)\) \*/',s):
    assert values[int(r[1])]==float(r[2].removesuffix('f'))
    total+=1
print('Authored literal-to-cache mapping PASS:',total,'coordinates')

assert total == 1081, 'Review authored-coordinate coverage after adding drawing caches'
