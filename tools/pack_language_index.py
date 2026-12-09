#!/usr/bin/env python3
"""Regenerate/check compact glyph metadata from the retained rich host fixture.

Run after intentionally updating language_data.h's rich glyphs[] table.
This does not rewrite fonts or translations and does not run build_languages.py.
"""
from pathlib import Path
import argparse,re
ROOT=Path(__file__).resolve().parents[1]
def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--check',action='store_true');args=ap.parse_args()
    path=ROOT/'include/language_data.h';source=path.read_text()
    rich=re.search(r'static const Glyph glyphs\[\]=\{(.*?)\};',source,re.S)
    assert rich,'missing retained glyph fixture'
    rows=[tuple(map(int,r)) for r in re.findall(r'\{(\d+),(\d+),(\d+),(\d+)\}',rich[1])]
    assert rows and all(0<=cp<=65535 and 0<=off<=65535 and 0<=jp-off<128 and w in (8,16) for cp,off,jp,w in rows)
    assert all(rows[i-1][0]<row[0] for i,row in enumerate(rows) if i)
    packed=',\n'.join('{%d,%d,%d}'%(cp,off,jp-off+(128 if w==16 else 0)) for cp,off,jp,w in rows)
    generated=re.sub(r'(static const GlyphIndex glyphIndices\[\]=\{\n).*?(\n\};)',lambda m:m[1]+packed+m[2],source,count=1,flags=re.S)
    if args.check:assert generated==source,'stale compact glyph index; run tools/pack_language_index.py'
    else:path.write_text(generated)
    print(f'{len(rows)} compact glyph entries match the original normal/Japanese offsets and widths')
if __name__=='__main__':main()
