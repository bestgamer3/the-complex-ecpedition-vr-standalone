#include "../src/native_head.h"
#include <cassert>
#include <cstdio>
using namespace complexvr;
int main(){
    float neutral[3][4]={{1,0,0,.1f},{0,1,0,1.6f},{0,0,1,-.1f}};
    float turned[3][4]={{0,0,1,.2f},{0,1,0,1.5f},{-1,0,0,.3f}};
    auto a=StampPose(neutral,100),b=StampPose(turned,115);
    assert(a.valid&&b.valid&&std::abs(PoseAngleDifference(a,b)-90)<1e-6);
    assert(PoseAngleDifference(a,a)<1e-6);
    ViewSample first{},next{};
    first.active=next.active=true;first.epoch=next.epoch=2;
    first.sequence=1;next.sequence=2;first.pose=a;next.pose=b;
    EyePairLatch latch{};
    auto l=latch.Read(first,0,105,0),r=latch.Read(next,1,119,45);
    assert(l.sequence==r.sequence&&l.pose.sampledAt==r.pose.sampledAt&&l.pose.tracking[0][0]==r.pose.tracking[0][0]);
    auto done=CompletePose(r,1,120);
    assert(done.pose.valid&&done.epoch==2&&done.sequence==1&&done.pair==1);
    FramePoseTag captured{done,1,125};
    assert(captured.Usable(2,140)&&!captured.Usable(3,140)&&!captured.Usable(2,124)&&!captured.Usable(2,601));
    // Newer tracking samples cannot alter the already captured frame's pose.
    next.pose.tracking[0][3]=99;
    assert(captured.render.pose.tracking[0][3]==.1f);
    PoseSubmitGate gate{};assert(gate.New(captured)&&gate.Discontinuity(captured));gate.Mark(captured);
    assert(!gate.New(captured)&&!gate.Discontinuity(captured));
    FramePoseTag later{CompletePose(next,2,145),2,150};
    assert(gate.New(later)&&!gate.Discontinuity(later)&&later.Usable(2,155));
    gate.Mark(later);assert(!gate.New(captured));
    next.epoch=3;next.snapYaw=45;next.pose=b;
    FramePoseTag snap{CompletePose(next,3,160),3,170};
    assert(snap.Usable(3,180)&&gate.New(snap)&&gate.Discontinuity(snap));
    // The submitted physical pose is unchanged by a virtual snap turn.
    assert(snap.render.pose.tracking[0][2]==1&&snap.render.pose.tracking[0][0]==0);
    next.active=false;assert(!CompletePose(next,4,180).pose.valid);
    next.active=true;assert(!CompletePose(next,4,110).pose.valid);
    float invalid[3][4]{};assert(!StampPose(invalid,0).valid);
    assert(PoseAngleDifference(a,{})<0);
    assert(!FramePoseTag{}.Usable(2,150));
    std::puts("PASS: shared physical pose, immutable capture tags, epoch and age gates, no duplicate submissions, snap discontinuity");
}
