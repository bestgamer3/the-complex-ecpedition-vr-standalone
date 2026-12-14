#include "../src/stance_math.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace complexvr;
int main(){
    const Stick neutral{0,0,true},down{0,-.9,true},left{-.9,0,true},right{.9,0,true};
    RightGestureGate gate;
    assert(gate.Step(down)==RightGesture::None);
    assert(gate.Step(neutral)==RightGesture::None);
    assert(gate.Step(down)==RightGesture::Down);
    for(int i=0;i<100;++i)assert(gate.Step(down)==RightGesture::None);
    assert(gate.Step(left)==RightGesture::None);
    gate.Step(neutral);assert(gate.Step(left)==RightGesture::Left);
    gate.Step(neutral);assert(gate.Step(right)==RightGesture::Right);
    gate.Step(neutral);assert(gate.Step({.6,-.8,true})==RightGesture::Down);
    gate.Step(neutral);assert(gate.Step({.8,-.8,true})==RightGesture::None);
    gate.Step({});assert(gate.Step(down)==RightGesture::None);
    ButtonGate b;assert(!b.Step(true,true));assert(!b.Step(true,false));
    assert(b.Step(true,true));assert(b.Step(true,true));assert(!b.Step(true,false));
    assert(b.Step(true,true));assert(!b.Step(false,true));assert(!b.Step(true,true));
    assert(!b.Step(true,false));assert(b.Step(true,true));
    Stance s=Stance::Standing;
    assert((s=NextStance(s))==Stance::Crouching);
    assert((s=NextStance(s))==Stance::Crawling);
    assert((s=NextStance(s))==Stance::Standing);
    assert(EffectiveStance(s,true)==Stance::Crouching);
    assert(EffectiveStance(Stance::Crouching,false)==Stance::Crouching);
    assert(EffectiveStance(Stance::Crawling,true)==Stance::Crawling);
    PhysicalCrouch pc;
    for(unsigned t=100;t<=500;t+=100)assert(!pc.Step(true,1.75,t));
    assert(pc.calibrated&&pc.baseline==1.75);
    assert(!pc.Step(true,1.40,600)); // brief dip
    assert(!pc.Step(true,1.70,700));
    assert(!pc.Step(true,1.40,800));
    assert(!pc.Step(true,1.40,900));
    assert(pc.Step(true,1.40,960));
    assert(pc.Step(true,1.53,1000)); // hysteresis
    assert(pc.Step(false,0,1100)); // invalid pose cannot trigger standing
    assert(pc.Step(true,1.70,1200));
    assert(pc.Step(true,1.70,1300));
    assert(!pc.Step(true,1.70,1360));
    assert(!pc.Step(true,1.40,1400));
    assert(!pc.Step(true,1.40,2000)); // long gap resets dwell
    assert(!pc.Step(true,std::numeric_limits<double>::quiet_NaN(),2100));
    pc.Reset();assert(!pc.calibrated);
    // No blocking sleeps; each timed key pulse is acknowledged by the adapter.
    StanceSequencer seq;
    assert(!seq.WantCtrl(Stance::Standing,0));
    assert(seq.WantCtrl(Stance::Crouching,10));
    assert(!seq.Observe(false,10)); // key not yet delivered
    assert(seq.WantCtrl(Stance::Crouching,100));seq.Observe(true,100);
    assert(seq.WantCtrl(Stance::Crouching,199));seq.Observe(true,199);
    assert(!seq.WantCtrl(Stance::Crouching,200));
    assert(!seq.Observe(true,200)); // key-up not yet delivered
    assert(!seq.WantCtrl(Stance::Crouching,205));
    assert(seq.Observe(false,205)&&seq.assumed==Stance::Crouching);
    assert(!seq.WantCtrl(Stance::Crawling,384));
    assert(seq.WantCtrl(Stance::Crawling,385));seq.Observe(true,385);
    assert(seq.WantCtrl(Stance::Crawling,1234));
    assert(!seq.WantCtrl(Stance::Crawling,1235));
    assert(seq.Observe(false,1235)&&seq.assumed==Stance::Crawling);
    assert(seq.WantCtrl(Stance::Standing,1415));seq.Observe(true,1415);
    assert(!seq.WantCtrl(Stance::Standing,1515));
    assert(seq.Observe(false,1515)&&seq.assumed==Stance::Standing);
    assert(seq.WantCtrl(EffectiveStance(Stance::Standing,true),1695));seq.Observe(true,1695);
    assert(!seq.WantCtrl(Stance::Crouching,1795));seq.Observe(false,1795);
    assert(!seq.WantCtrl(EffectiveStance(Stance::Crouching,false),2000)); // manual stays crouched
    assert(seq.WantCtrl(Stance::Standing,2000));seq.Observe(true,2000);
    seq.Pause(true);assert(!seq.known);assert(!seq.WantCtrl(Stance::Crawling,3000));
    seq.SyncStanding(3000);assert(seq.known&&seq.assumed==Stance::Standing);
    assert(!seq.WantCtrl(Stance::Crouching,3179));
    assert(seq.WantCtrl(Stance::Crouching,3180));seq.Observe(false,3180);
    seq.Pause(false);assert(seq.known); // no delivered press to lose
    // Returning from a crawl to automatic crouch schedules stand, then crouch.
    seq.assumed=Stance::Crawling;seq.ready=0;
    assert(seq.WantCtrl(Stance::Crouching,4000));seq.Observe(true,4000);
    assert(!seq.WantCtrl(Stance::Crouching,4100));seq.Observe(false,4100);
    assert(seq.assumed==Stance::Standing);
    assert(seq.WantCtrl(Stance::Crouching,4280));seq.Observe(true,4280);
    assert(!seq.WantCtrl(Stance::Crouching,4380));seq.Observe(false,4380);
    assert(seq.assumed==Stance::Crouching);
    puts("PASS: neutral-gated gestures and B, stance cycling, timed Ctrl taps/hold, physical crouch calibration/dwell/hysteresis, manual precedence, interruption and sync");
}
