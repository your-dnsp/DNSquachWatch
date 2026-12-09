#include "alley_bg.h"
#include "alley_surface.h"
#include "theme.h"
#include "settings.h"
#include <vector>
#include <fstream>
#include <iterator>
#include <cassert>
#include <cstdio>
namespace Theme {uint16_t BG=0;uint16_t overlayDim(){return 0;}uint16_t blend(uint16_t a,uint16_t,uint16_t){return a;}}
namespace Settings {bool pack=false;void setArtPackReady(bool p){pack=p;}}
int main(){
 std::ifstream f("../microSD-content/DNSP Content/v2.0/packs/ALLEYCAT.PAK",std::ios::binary);
 std::vector<uint8_t> original((std::istreambuf_iterator<char>(f)),{});assert(!original.empty());
 assert(AlleyBg::loadFromMemory(original.data(),original.size())&&AlleyBg::ready());
 char line[48];assert(AlleyBg::lineCount(0)>0&&AlleyBg::line(0,0,line,sizeof line)&&line[0]);
 auto corrupt=original;corrupt.back()^=1;assert(!AlleyBg::loadFromMemory(corrupt.data(),corrupt.size()));
 assert(!AlleyBg::loadFromMemory(original.data(),127));
 corrupt=original;corrupt[24]=corrupt[25]=corrupt[26]=corrupt[27]=0xff;assert(!AlleyBg::loadFromMemory(corrupt.data(),corrupt.size()));
 assert(AlleyBg::loadFromMemory(original.data(),original.size()));
 constexpr size_t n=320*120;std::vector<uint8_t> pixels(n+64,0x5a);
 for(int base:{0,120}){
  std::fill(pixels.begin(),pixels.end(),0x5a);
  for(int y=-100;y<450;y++)for(int x=-10;x<330;x++)AlleySurface::put(pixels.data()+32,320,120,base,x,y,0xc3);
  for(size_t i=0;i<32;i++)assert(pixels[i]==0x5a&&pixels[n+32+i]==0x5a);
  for(size_t i=32;i<n+32;i++)assert(pixels[i]==0xc3);
 }
 AlleyBg::cardGone();assert(!AlleyBg::ready());
 puts("Alley pack: real CRC/layout/text validation, corruption fallback and both half-frame bounds PASS");
}
