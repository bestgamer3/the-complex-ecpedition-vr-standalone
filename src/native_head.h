#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include "vr_math.h"
namespace complexvr {
// Adapted from Portal RTX Alpha7b: steady_head.h, camera_orientation.h,
// stereo_math.h and compositor_cycle.h. Unreal uses forward/right/up,
// unlike Source's forward/left/up convention.
inline float cosine(float degrees){return std::cos(degrees*float(pi/180.0));}
#include "portal_reference/steady_head.h"
struct Basis { double m[3][3]{}; };
struct Vec3 { double x=0,y=0,z=0; };
struct Rotator { double pitch=0,yaw=0,roll=0; };
inline bool ValidPose(const float (&m)[3][4]){
    for(int i=0;i<3;++i)for(int j=0;j<4;++j)if(!std::isfinite(m[i][j]))return false;
    for(int i=0;i<3;++i)for(int j=i;j<3;++j){
        double d=0;for(int k=0;k<3;++k)d+=double(m[k][i])*m[k][j];
        if(std::abs(d-(i==j?1.:0.))>0.025)return false;
    }
    double det=m[0][0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1])-m[0][1]*(m[1][0]*m[2][2]-m[1][2]*m[2][0])+m[0][2]*(m[1][0]*m[2][1]-m[1][1]*m[2][0]);
    return std::abs(det-1.)<0.05;
}
inline Basis HmdBasis(const float (&m)[3][4]){
    return {{{m[2][2],-m[2][0],-m[2][1]},
             {-m[0][2],m[0][0],m[0][1]},
             {-m[1][2],m[1][0],m[1][1]}}};
}
inline Basis RotateYaw(Basis b,double degrees){
    double c=std::cos(degrees*pi/180.),s=std::sin(degrees*pi/180.);
    for(int j=0;j<3;++j){double x=b.m[0][j],y=b.m[1][j];b.m[0][j]=c*x-s*y;b.m[1][j]=s*x+c*y;}
    return b;
}
inline double Heading(const Basis& b){
    if(std::hypot(b.m[0][0],b.m[1][0])<1e-6)return std::atan2(-b.m[0][1],b.m[1][1])*180./pi;
    return std::atan2(b.m[1][0],b.m[0][0])*180./pi;
}
inline Rotator ToRotator(const Basis& b){
    double h=std::hypot(b.m[0][0],b.m[1][0]);
    // At vertical use an equivalent yaw/roll branch rather than a 180-degree jump.
    return {std::atan2(b.m[2][0],h)*180./pi,Heading(b),h<1e-6?0.:std::atan2(-b.m[2][1],b.m[2][2])*180./pi};
}
inline Vec3 EyeOffset(const Basis& b,Vec3 openvrEye,double unitsPerMeter){
    // OpenVR eye-local right/up/back -> UE camera-local forward/right/up.
    return {unitsPerMeter*(-b.m[0][0]*openvrEye.z+b.m[0][1]*openvrEye.x+b.m[0][2]*openvrEye.y),
            unitsPerMeter*(-b.m[1][0]*openvrEye.z+b.m[1][1]*openvrEye.x+b.m[1][2]*openvrEye.y),
            unitsPerMeter*(-b.m[2][0]*openvrEye.z+b.m[2][1]*openvrEye.x+b.m[2][2]*openvrEye.y)};
}
inline bool ValidEyes(const Vec3 (&e)[2]){
    for(auto p:e)if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||std::abs(p.x)>.1||std::abs(p.y)>.1||std::abs(p.z)>.1)return false;
    double ipd=e[1].x-e[0].x;return ipd>=.045&&ipd<=.085&&e[0].x<0&&e[1].x>0;
}
// Scale only the physical stereo baseline, keeping the same midpoint.
// Zero depth is a diagnostic: two optical projections of one center camera.
inline void ScaleEyePair(const Vec3 (&in)[2],double depth,Vec3 (&out)[2]){
    depth=std::clamp(depth,0.,1.);
    const Vec3 mid{(in[0].x+in[1].x)*.5,(in[0].y+in[1].y)*.5,(in[0].z+in[1].z)*.5};
    for(unsigned i=0;i<2;++i)out[i]={mid.x+(in[i].x-mid.x)*depth,mid.y+(in[i].y-mid.y)*depth,mid.z+(in[i].z-mid.z)*depth};
}
// Keep the physical tracking-space transform, not the UE rotator or snap yaw.
// The compositor corrects physical head motion only.
struct PoseStamp {
    float tracking[3][4]{};
    std::uint64_t sampledAt=0;
    bool valid=false;
};
inline PoseStamp StampPose(const float (&m)[3][4],std::uint64_t now){
    PoseStamp s{};if(!ValidPose(m))return s;
    for(int i=0;i<3;++i)for(int j=0;j<4;++j)s.tracking[i][j]=m[i][j];
    s.sampledAt=now;s.valid=true;return s;
}
struct ViewSample { Basis relative{}; Vec3 eyes[2]{}; bool active=false; std::uint64_t sequence=0,epoch=0; double snapYaw=0.; PoseStamp pose{}; };
struct CompletedPose {
    PoseStamp pose{};std::uint64_t epoch=0,sequence=0,pair=0,completedAt=0;
};
inline CompletedPose CompletePose(const ViewSample& s,std::uint64_t pair,std::uint64_t now){
    if(!s.active||!s.pose.valid||!s.epoch||!s.sequence||!pair||now<s.pose.sampledAt)return {};
    return {s.pose,s.epoch,s.sequence,pair,now};
}
struct FramePoseTag {
    CompletedPose render{};std::uint64_t capture=0,capturedAt=0;
    bool Usable(std::uint64_t epoch,std::uint64_t now)const{
        // Never attach a new pose to an old/stale/cross-mode texture.
        return capture&&render.pose.valid&&render.pair&&render.sequence&&render.epoch==epoch&&
            render.pose.sampledAt<=render.completedAt&&render.completedAt<=capturedAt&&capturedAt<=now&&
            now-render.pose.sampledAt<=500;
    }
};
struct PoseSubmitGate {
    std::uint64_t lastCapture=0,lastEpoch=0;
    bool New(const FramePoseTag& f)const{return f.capture>lastCapture;}
    bool Discontinuity(const FramePoseTag& f)const{return lastEpoch!=f.render.epoch;}
    void Mark(const FramePoseTag& f){lastCapture=f.capture;lastEpoch=f.render.epoch;}
};
inline double PoseAngleDifference(const PoseStamp& a,const PoseStamp& b){
    if(!a.valid||!b.valid)return -1.;
    double trace=0;for(int i=0;i<3;++i)for(int j=0;j<3;++j)trace+=double(a.tracking[i][j])*b.tracking[i][j];
    return std::acos(std::clamp((trace-1.)*.5,-1.,1.))*180./pi;
}
// Hold a single compositor sample for both engine eye calls, even if the
// worker publishes a new sample between them. Repeated eye index starts a
// new pair. Pose metadata follows the pair; DXGI association is best effort.
struct EyePairLatch {
    ViewSample sample{}; unsigned mask=0; std::uint64_t stamp=0; double baseYaw=0;
    Vec3 center{}; double units=100.;
    ViewSample Read(ViewSample newest,unsigned eye,std::uint64_t now,double gameYaw,Vec3 gameCenter={},double worldScale=100.){
        if(eye>1)return newest;
        unsigned bit=1u<<eye;
        if(!mask||mask==3||(mask&bit)||now-stamp>100){
            sample=newest;mask=0;stamp=now;baseYaw=gameYaw;center=gameCenter;units=worldScale;
        }
        mask|=bit;return sample;
    }
};
struct NativeHeadPose {
    SteadyHead steady{}; bool centered=false; double centerYaw=0;
    void Reset(){steady={};centered=false;centerYaw=0;}
    bool Update(const float (&m)[3][4],unsigned now,Basis& relative){
        if(!ValidPose(m)||!steady_accept(&steady,m,now,0))return false;
        auto b=HmdBasis(m);
        if(!centered){centerYaw=Heading(b);centered=true;}
        relative=RotateYaw(b,-centerYaw);return true;
    }
};
}
