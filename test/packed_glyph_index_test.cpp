#include <stddef.h>
#include <stdint.h>
#include "glyph_decode.h"
#include "language_data.h"
#include "glyph_expected.h"
#include <cassert>
#include <cstdio>
int main(){
 assert(glyphCount==sizeof expectedGlyph/sizeof expectedGlyph[0]);uint8_t out[32];
 for(size_t i=0;i<glyphCount;++i){auto g=glyphAt(i);assert(!i||g.cp>glyphAt(i-1).cp);
  for(int jp=0;jp<2;jp++){
   assert(GlyphDecode::decode(glyphBits,sizeof glyphBits,jp?g.jpOffset:g.offset,g.width,out));
   uint32_t h=2166136261u;for(unsigned j=0;j<g.width*2;j++)h=(h^out[j])*16777619u;
   assert(h==expectedGlyph[i][jp]);
  }
 }
 puts("Compact glyph index: all 646 normal/Japanese metadata and bitmaps unchanged PASS");
}
