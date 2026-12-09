#include "test_util.h"
#include "../src/sense_cyd/csi_motion_model.h"
#include "sense_store.h"
#include <cstring>
#include <cstdint>

int main() {
    using Model=CsiMotionModel;
    using Enc=Model::SampleEncoding;
    suite("Actual CSI motion model");
    Model m;
    m.reset(0,3000,1000);
    ck("starts calibrating",!m.calibrated() && m.state()==Model::State::CALIBRATING);
    m.addSample(nullptr,128,-45,1,false,Enc::SIGNED_8_IMAG_REAL);
    int8_t zero[128]={};
    m.addSample(zero,sizeof zero,-45,2,false,Enc::SIGNED_8_IMAG_REAL);
    m.addSample(zero,4,-45,3,false,Enc::SIGNED_8_IMAG_REAL);
    ck("invalid/zero energy data does not invent carriers",m.carriers()==0);
    int8_t tones[128];
    for(unsigned i=0;i<64;++i){tones[i*2]=10;tones[i*2+1]=20+(i%5);}
    uint32_t accepted=0;
    for(uint32_t t=25;t<=10000;t+=25){
        m.addSample(tones,sizeof tones,-45,t,false,Enc::SIGNED_8_IMAG_REAL);
        m.tick(t,++accepted,0);
    }
    ck("classic int8 CSI uses the 50 data tones",m.carriers()==50);
    ck("steady calibration completes",m.calibrated() && m.calibrationPercent(10000)==100);
    ck("constant calibrated channel stays still",m.state()==Model::State::STILL && m.motionScore()<12);
    ck("healthy sample rate is measured",m.samplesPerSecond()==40 && m.reliability()>50);
    m.tick(18000,accepted,0);
    ck("lost samples report insufficient data",m.state()==Model::State::INSUFFICIENT_SAMPLES);
    m.reset(UINT32_MAX-2000u,3000,1000);
    ck("calibration timer wraps safely",m.calibrationPercent(499)==83);
    m.addSample(tones,128,-45,500,true,Enc::SIGNED_8_IMAG_REAL);
    ck("invalid first word lies in excluded guard tones",m.carriers()==50);

    suite("Sensing session storage");
    ck("session starts",SenseStore::begin());
    SenseReport r{};r.state=SENSE_STATE_MOTION;r.score=81;r.presence=true;
    SenseStore::status(r,UINT32_MAX-499u);
    ck("status may be newer than caller timestamp",SenseStore::fresh(UINT32_MAX-500u));
    r.state=SENSE_STATE_STILL;r.score=0;r.presence=false;
    SenseStore::status(r,500);
    SenseStore::Event ev[2]{};
    ck("movement closes across timer wrap",SenseStore::events(ev,2)==1 && !ev[0].open && ev[0].ms==1000);
    ck("motion time wraps safely",SenseStore::sinceMotion(500)==1000);
    ck("presence is retained per sample",SenseStore::presenceAt(0) && !SenseStore::presenceAt(1));
    for(unsigned i=0;i<1000;++i){r.score=i%101;SenseStore::status(r,1000+i);}
    ck("history is bounded and oldest entry advances",SenseStore::count()==SenseStore::HISTORY && SenseStore::scoreAt(0)==200%101);
    SenseStore::router(123,-50,40,20,100,80,UINT32_MAX-1000u);
    SenseStore::tick(3000);
    ck("router survives wrap before expiry",SenseStore::router().live);
    SenseStore::tick(5000);
    ck("stale router expires",!SenseStore::router().live);
    SenseStore::end();
    ck("leaving releases session history",!SenseStore::heard() && SenseStore::count()==0 && SenseStore::events(ev,2)==0);
    ck("new session forgets old movement",SenseStore::begin() && SenseStore::sinceMotion(0)==UINT32_MAX);
    SenseStore::end();
    return report();
}
