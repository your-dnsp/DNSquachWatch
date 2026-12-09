#include "../src/alley/developer_animations.h"
#include <cassert>
#include <cstdio>
int main(){uint32_t hash=2166136261u;auto byte=[&](int v){hash=(hash^uint8_t(v))*16777619u;};unsigned count=0;
 for(unsigned i=0;i<AlleyAnimations::ClipCount;i++){
  const auto& c=AlleyAnimations::get(static_cast<AlleyAnimations::Id>(i));assert(c.count>0&&c.count<=8);
  byte(c.enabled);byte(c.loop);byte(c.count);count+=c.count;
  for(unsigned j=0;j<c.count;j++){const auto& f=c.frames[j];byte(f.leftSprite);byte(f.rightSprite);byte(f.frontSprite);byte(f.rearSprite);byte(f.durationMs);byte(f.durationMs>>8);byte(f.offsetX);byte(f.offsetY);byte(f.visible);byte(f.mirrorLeft);byte(f.mirrorRight);byte(f.mirrorFront);byte(f.mirrorRear);}
 }
 assert(hash==0x102c2540u);printf("All 29 companion animations, %u authored frames unchanged PASS\n",count);
}
