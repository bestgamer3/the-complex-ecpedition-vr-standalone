#pragma once
#include <cmath>
#include "vr_math.h"
namespace complexvr {
// UE's positive yaw turns right. x = right, y = forward in stick space.
struct Stick { double x=0, y=0; bool valid=false; };
inline bool ValidStick(Stick s){return s.valid&&std::isfinite(s.x)&&std::isfinite(s.y)&&std::abs(s.x)<=1.05&&std::abs(s.y)<=1.05;}
inline double StickMagnitude(Stick s){return std::hypot(s.x,s.y);}
struct SnapGate {
    bool armed=false;
    void Reset(){armed=false;}
    int Step(Stick s){
        if(!ValidStick(s)){Reset();return 0;}
        if(StickMagnitude(s)<=.25){armed=true;return 0;}
        if(armed&&std::abs(s.x)>=.65&&std::abs(s.x)>std::abs(s.y)){
            armed=false;return s.x>0?1:-1;
        }
        return 0;
    }
};
constexpr unsigned ForwardKey=1,BackKey=2,LeftKey=4,RightKey=8;
// Digital movement approximates the desired world direction by the nearest
// of eight WASD directions. No changes to game movement speed.
inline unsigned DirectionKeys(double x,double y,double relativeYaw){
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(relativeYaw)||std::hypot(x,y)<1e-6)return 0;
    const double angle=std::atan2(x,y)*180./pi+relativeYaw;
    const int sector=(int(std::lround(WrapDegrees(angle)/45.))+8)%8;
    constexpr unsigned dirs[8]={ForwardKey,ForwardKey|RightKey,RightKey,BackKey|RightKey,BackKey,BackKey|LeftKey,LeftKey,ForwardKey|LeftKey};
    return dirs[sector];
}
struct MoveGate {
    bool armed=false,moving=false;
    void Reset(){armed=moving=false;}
    unsigned Step(Stick s,double relativeYaw){
        if(!ValidStick(s)||!std::isfinite(relativeYaw)){Reset();return 0;}
        const double mag=StickMagnitude(s);
        if(mag<=.19){armed=true;moving=false;return 0;}
        if(!armed)return 0;
        if(!moving&&mag<.32)return 0;
        if(moving&&mag<=.23){moving=false;return 0;}
        moving=true;return DirectionKeys(s.x,s.y,relativeYaw);
    }
};
}
