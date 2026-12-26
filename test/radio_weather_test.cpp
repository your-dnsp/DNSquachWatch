#include "radio_weather.h"
#include <cassert>
#include <cstdio>
struct Source { unsigned channelActivity(unsigned i) const {return i*7;} };
int main() {
    RadioWeather w{};
    Source s;
    w.update(UINT32_MAX-499,UINT32_MAX-5,1,s);
    w.update(500,4,6,s);
    assert(w.frames==10 && w.adverts==5 && w.count==2);
    assert(w.sample(0,12)==91 && w.sample(2,0)==255 && w.sample(0,13)==255);
    w.update(500,77,77,s);assert(w.count==2);
    w.held=true;w.update(1500,100,30,s);assert(w.count==2);
    w.held=false;w.update(3500,34,36,s);
    assert(w.frames==10 && w.count==5 && w.sample(2,0)==255 && w.sample(3,0)==7);
    for (int i=1;i<=90;++i) w.update(3500+i*1000,34+i,36+i,s);
    assert(w.count==60 && w.sample(59,0)==7 && w.sample(60,0)==255);
    w.update(200000,180,180,s);assert(w.count==1);
    puts("Radio weather timing, wrap, hold, gaps and bounds PASS");
}
