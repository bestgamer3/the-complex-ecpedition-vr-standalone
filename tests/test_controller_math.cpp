#include "../src/controller_math.h"
#include "../src/native_head.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace complexvr;
int main(){
    Stick center{0,0,true},right{.95,0,true},left{-.95,0,true},up{0,.95,true},down{0,-.95,true};
    SnapGate turn;
    assert(turn.Step(right)==0); // no startup turn on deflected stick
    assert(turn.Step(center)==0&&turn.armed);
    assert(turn.Step(right)==1&&!turn.armed);
    for(int i=0;i<300;++i)assert(turn.Step(right)==0);
    assert(turn.Step(left)==0); // no reversal until center
    assert(turn.Step(center)==0);
    assert(turn.Step(left)==-1);
    assert(turn.Step(center)==0);
    assert(turn.Step(up)==0&&turn.armed);
    assert(turn.Step(down)==0);
    assert(turn.Step({.66,.9,true})==0);
    assert(turn.Step({.5,0,true})==0);
    assert(turn.Step({0,0,false})==0&&!turn.armed);
    assert(turn.Step(right)==0);
    assert(turn.Step(center)==0);
    assert(turn.Step({std::numeric_limits<double>::quiet_NaN(),0,true})==0&&!turn.armed);
    MoveGate move;
    assert(move.Step(up,0)==0);
    assert(move.Step(center,0)==0);
    assert(move.Step(up,0)==ForwardKey);
    assert(move.Step(down,0)==BackKey);
    assert(move.Step(left,0)==LeftKey);
    assert(move.Step(right,0)==RightKey);
    assert(move.Step({.5,.5,true},0)==(ForwardKey|RightKey));
    assert(move.Step({0,.28,true},0)==ForwardKey);
    assert(move.Step({0,.2,true},0)==0);
    assert(move.Step({0,.28,true},0)==0);
    assert(move.Step({0,.34,true},0)==ForwardKey);
    assert(move.Step(center,0)==0);
    assert(move.Step({0,0,false},0)==0&&!move.armed);
    assert(move.Step(up,0)==0);
    assert(move.Step(center,0)==0);
    assert(move.Step(up,45)==(ForwardKey|RightKey));
    assert(move.Step(up,-45)==(ForwardKey|LeftKey));
    assert(move.Step(up,90)==RightKey);
    assert(move.Step(up,-90)==LeftKey);
    assert(move.Step(up,180)==BackKey);
    assert(move.Step(up,360)==ForwardKey);
    assert(move.Step(down,90)==LeftKey);
    assert(move.Step(right,90)==BackKey);
    assert(move.Step(left,90)==ForwardKey);
    assert(move.Step(up,225)==(BackKey|LeftKey));
    assert(move.Step(up,45+30)==RightKey);
    double yaw=0;for(int i=0;i<8;++i)yaw=WrapDegrees(yaw+45);assert(std::abs(yaw)<1e-8);
    // Both eye calls must share a snap sample even if the next pose/turn
    // is published between calls. Eye offsets are rotated together.
    EyePairLatch latch;ViewSample a{},b{};a.active=b.active=true;a.snapYaw=0;b.snapYaw=45;a.epoch=1;b.epoch=2;
    a.relative=b.relative=Basis{{{1,0,0},{0,1,0},{0,0,1}}};
    auto l=latch.Read(a,0,100,0);auto r=latch.Read(b,1,101,0);
    assert(l.snapYaw==0&&r.snapYaw==0&&r.epoch==1);
    l=latch.Read(b,0,102,0);r=latch.Read(b,1,103,0);
    assert(l.snapYaw==45&&r.snapYaw==45&&l.epoch==2&&r.epoch==2);
    auto basis=RotateYaw(l.relative,latch.baseYaw+l.snapYaw);assert(std::abs(Heading(basis)-45)<1e-8);
    auto le=EyeOffset(basis,{-.032,0,0},100),re=EyeOffset(basis,{.032,0,0},100);
    assert(std::abs(std::hypot(re.x-le.x,re.y-le.y)-6.4)<1e-8);
    puts("PASS: four movement directions, diagonals, neutral arming, deadzone, turn direction, no repeat, wrap, view-relative movement, stereo snap latch and IPD");
}
