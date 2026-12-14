#include "../src/native_head.h"
#include <cassert>
#include <cstdio>
using namespace complexvr;
static bool near(double a,double b,double tol=1e-4){return std::abs(a-b)<tol;}
// Build UE orientation basis with Unreal FRotator convention, then transform
// it back into the OpenVR right/up/back convention to test the adapter.
static Basis fromRot(double p,double y,double r){
    double cp=std::cos(p*pi/180),sp=std::sin(p*pi/180),cy=std::cos(y*pi/180),sy=std::sin(y*pi/180),cr=std::cos(r*pi/180),sr=std::sin(r*pi/180);
    return {{{cp*cy,sr*sp*cy-cr*sy,-cr*sp*cy-sr*sy},
             {cp*sy,sr*sp*sy+cr*cy,-cr*sp*sy+sr*cy},
             {sp,-sr*cp,cr*cp}}};
}
static void pose(double p,double y,double r,float (&m)[3][4]){
    auto b=fromRot(p,y,r);for(int j=0;j<3;++j){m[0][j]=m[1][j]=m[2][j]=0;}
    m[0][0]=b.m[1][1];m[1][0]=b.m[2][1];m[2][0]=-b.m[0][1];
    m[0][1]=b.m[1][2];m[1][1]=b.m[2][2];m[2][1]=-b.m[0][2];
    m[0][2]=-b.m[1][0];m[1][2]=-b.m[2][0];m[2][2]=b.m[0][0];
    m[0][3]=m[1][3]=m[2][3]=0;
}
static void same(Basis a,Basis b){for(int i=0;i<3;i++)for(int j=0;j<3;j++)assert(near(a.m[i][j],b.m[i][j]));}
int main(){
    float m[3][4]{};Basis b{};NativeHeadPose track{};
    pose(0,35,0,m);assert(track.Update(m,0,b));same(b,fromRot(0,0,0));
    pose(10,50,5,m);assert(track.Update(m,11,b));same(b,fromRot(10,15,5));
    auto r=ToRotator(RotateYaw(b,90));assert(near(r.pitch,10)&&near(r.yaw,105)&&near(r.roll,5));
    // No change in normal fast reversals; reject an isolated pose jump.
    track.Reset();pose(0,0,0,m);assert(track.Update(m,0,b));
    for(unsigned k=1;k<=100;k++){double y=30*std::sin(k*.32);pose(0,y,0,m);assert(track.Update(m,k*11,b));assert(near(ToRotator(b).yaw,y));}
    pose(0,170,0,m);assert(!track.Update(m,1111,b));pose(0,16,0,m);assert(track.Update(m,1122,b));
    pose(0,0,0,m);m[0][0]=2;assert(!track.Update(m,1133,b));
    // Exact equivalent rotations through zenith, nadir and yaw wrap.
    for(int p=-110;p<=110;++p){pose(p,175+p*.1,24,m);assert(ValidPose(m));b=HmdBasis(m);r=ToRotator(b);same(b,fromRot(r.pitch,r.yaw,r.roll));}
    // IPD offsets in game units and rotating camera space.
    Vec3 eyes[2]={{-.032,0,0},{.032,0,0}};assert(ValidEyes(eyes));
    auto l=EyeOffset(fromRot(0,0,0),eyes[0],100),rr=EyeOffset(fromRot(0,0,0),eyes[1],100);
    assert(near(l.y,-3.2)&&near(rr.y,3.2)&&near(l.x,0)&&near(rr.z,0));
    l=EyeOffset(fromRot(0,90,0),eyes[0],100);rr=EyeOffset(fromRot(0,90,0),eyes[1],100);assert(near(l.x,3.2)&&near(rr.x,-3.2)&&near(l.y,0));
    l=EyeOffset(fromRot(0,0,90),eyes[0],100);assert(near(l.z,3.2));
    Vec3 scaled[2]{};ScaleEyePair(eyes,0.,scaled);
    assert(near(scaled[0].x,scaled[1].x)&&near(scaled[0].y,scaled[1].y)&&near(scaled[0].z,scaled[1].z));
    auto zeroL=EyeOffset(fromRot(25,67,15),scaled[0],100),zeroR=EyeOffset(fromRot(25,67,15),scaled[1],100);
    assert(near(zeroL.x,zeroR.x)&&near(zeroL.y,zeroR.y)&&near(zeroL.z,zeroR.z));
    ScaleEyePair(eyes,1.,scaled);assert(near(scaled[0].x,-.032)&&near(scaled[1].x,.032));
    Vec3 asymmetric[2]={{-.030,.002,.01},{.034,.004,.02}};
    ScaleEyePair(asymmetric,0.,scaled);assert(near(scaled[0].x,.002)&&near(scaled[1].x,.002)&&near(scaled[0].y,.003)&&near(scaled[1].z,.015));
    eyes[0].x=-.2;assert(!ValidEyes(eyes));
    // Same sampled head orientation AND game base heading across both eyes.
    EyePairLatch pair{};ViewSample a{},c{};a.active=true;a.sequence=1;c.active=true;c.sequence=2;
    assert(pair.Read(a,0,100,10).sequence==1);assert(pair.Read(c,1,111,40).sequence==1&&near(pair.baseYaw,10));
    assert(pair.Read(c,1,122,30).sequence==2);assert(pair.Read(a,0,133,20).sequence==2&&near(pair.baseYaw,30));
    assert(pair.Read(a,0,144,0).sequence==1);assert(pair.Read(c,0,155,15).sequence==2);assert(pair.Read(a,1,300,25).sequence==1);
    EyePairLatch centerPair{};a.epoch=20;c.epoch=21;
    assert(centerPair.Read(a,0,100,10,{100,200,300},100).epoch==20);
    assert(centerPair.Read(c,1,111,40,{110,250,400},200).epoch==20);
    assert(centerPair.mask==3&&near(centerPair.center.x,100)&&near(centerPair.center.y,200)&&near(centerPair.center.z,300)&&near(centerPair.units,100)&&near(centerPair.baseYaw,10));
    assert(centerPair.Read(c,1,120,30,{110,250,400},200).epoch==21);
    assert(near(centerPair.center.x,110)&&near(centerPair.units,200));
    std::puts("PASS: Portal pose spike guard, Unreal axis conversion, rotation reconstruction, yaw recenter, runtime eye offsets, shared stereo sample");
}
