#include "sense_frame_kind.h"
#include <cassert>
#include <cstdio>
using namespace SenseFrames;
int main(){
 KindLock l;l.reset();const auto g=kindOf(SHAPE_11G,128),ht=kindOf(SHAPE_HT20,128),b=kindOf(SHAPE_11B,128);
 for(int i=0;i<7;i++)l.note(g);assert(!l.review()&&l.locked==KIND_NONE);
 l.note(g);l.note(g);assert(!l.review()&&l.accept(g)&&!l.accept(ht));
 for(int i=0;i<12;i++)l.note(ht);assert(!l.review()&&l.accept(g));
 for(int i=0;i<70;i++)l.note(ht);assert(l.review()&&l.accept(ht));
 l.reset();for(int i=0;i<50;i++)l.note(b);for(int i=0;i<8;i++)l.note(g);l.review();assert(l.accept(g));
 assert(!l.accept(kindOf(SHAPE_11G,129)));char name[24];kindName(g,name,sizeof name);assert(strstr(name,"11g")&&strstr(name,"128"));
 puts("CSI frame-kind lock: calibration, dominant-frame hysteresis, length and 11b handling PASS");
}
