#pragma once
#include <cmath>
#include <cstdint>
#include "controller_math.h"
namespace complexvr {
// Share one neutral latch between horizontal turns and downward gestures.
// Crossing straight from down to left cannot trigger an accidental turn.
enum class RightGesture { None, Left, Right, Down };
struct RightGestureGate {
    bool armed=false;
    void Reset(){armed=false;}
    RightGesture Step(Stick s){
        if(!ValidStick(s)){Reset();return RightGesture::None;}
        if(StickMagnitude(s)<=.25){armed=true;return RightGesture::None;}
        if(!armed)return RightGesture::None;
        if(std::abs(s.x)>=.65&&std::abs(s.x)>std::abs(s.y)){
            armed=false;return s.x>0?RightGesture::Right:RightGesture::Left;
        }
        if(s.y<=-.65&&-s.y>std::abs(s.x)){
            armed=false;return RightGesture::Down;
        }
        return RightGesture::None;
    }
};
// A button already held at startup, on focus regain, or on reconnection
// must be released first. Preserve key-down while the physical button is held.
struct ButtonGate {
    bool armed=false;
    void Reset(){armed=false;}
    bool Step(bool valid,bool pressed){
        if(!valid){Reset();return false;}
        if(!pressed){armed=true;return false;}
        return armed;
    }
};
enum class Stance { Standing, Crouching, Crawling };
inline Stance NextStance(Stance s){return s==Stance::Standing?Stance::Crouching:s==Stance::Crouching?Stance::Crawling:Stance::Standing;}
inline Stance EffectiveStance(Stance manual,bool physical){return manual==Stance::Standing&&physical?Stance::Crouching:manual;}
inline const char* StanceName(Stance s){return s==Stance::Standing?"standing":s==Stance::Crouching?"crouching":"crawling";}
// Standing-space HMD Y is in meters. Calibrate against a stable baseline,
// not the game's virtual camera. Use hysteresis and a dwell time to reject
// bobbing, small head tilts, and single-frame pose spikes.
struct PhysicalCrouch {
    double enterDrop=.28,exitDrop=.16;
    bool calibrated=false,crouched=false,calibrating=false,pending=false;
    double baseline=0,anchor=0,lastHeight=0;
    std::uint64_t since=0,lastTime=0;
    void Reset(){calibrated=crouched=calibrating=pending=false;baseline=anchor=lastHeight=0;since=lastTime=0;}
    void Pause(){pending=calibrating=false;lastTime=0;}
    bool Step(bool valid,double y,std::uint64_t now){
        if(!valid||!std::isfinite(y)||y<-.5||y>3.0){Pause();return crouched;}
        if(lastTime&&(now<lastTime||now-lastTime>250)){pending=calibrating=false;}
        lastTime=now;lastHeight=y;
        if(!calibrated){
            if(!calibrating||std::abs(y-anchor)>.04){calibrating=true;anchor=y;since=now;}
            else if(now-since>=400){baseline=y;calibrated=true;calibrating=false;}
            return false;
        }
        const double drop=baseline-y;
        const bool crossed=crouched?drop<=exitDrop:drop>=enterDrop;
        if(!crossed){pending=false;return crouched;}
        if(!pending){pending=true;since=now;}
        else if(now-since>=160){crouched=!crouched;pending=false;}
        return crouched;
    }
};
// Inferred keyboard protocol: short Left Ctrl toggles standing/crouching;
// a long press requests crawl, and a short press exits crawl to standing.
// No game stance readback: this is a command sequencer, not engine state.
// Timing starts only after the key adapter reports successful key-down.
struct StanceSequencer {
    enum class Phase { Idle, Press, Hold, Release };
    Phase phase=Phase::Idle;
    Stance assumed=Stance::Standing,target=Stance::Standing;
    bool known=true;
    std::uint64_t until=0,ready=0;
    std::uint64_t tapMs=100,crawlMs=850,gapMs=180;
    bool WantCtrl(Stance desired,std::uint64_t now){
        if(!known)return false;
        if(phase==Phase::Hold){if(now<until)return true;phase=Phase::Release;}
        if(phase==Phase::Release)return false;
        // Re-evaluate a press that has not been delivered yet.
        if(phase==Phase::Press)phase=Phase::Idle;
        if(now<ready||desired==assumed)return false;
        target=desired==Stance::Crawling?Stance::Crawling:assumed==Stance::Crawling?Stance::Standing:desired;
        phase=Phase::Press;return true;
    }
    bool Observe(bool ctrlHeld,std::uint64_t now){
        if(phase==Phase::Press&&ctrlHeld){phase=Phase::Hold;until=now+(target==Stance::Crawling?crawlMs:tapMs);}
        else if(phase==Phase::Hold&&!ctrlHeld){known=false;phase=Phase::Idle;}
        else if(phase==Phase::Release&&!ctrlHeld){assumed=target;phase=Phase::Idle;ready=now+gapMs;return true;}
        return false;
    }
    // Do not silently repeat a potentially half-delivered toggle after an
    // interruption. Require explicit standing sync in this situation.
    void Pause(bool ctrlHeld){
        if(ctrlHeld||phase==Phase::Hold||phase==Phase::Release)known=false;
        phase=Phase::Idle;
    }
    void SyncStanding(std::uint64_t now){assumed=target=Stance::Standing;phase=Phase::Idle;known=true;until=0;ready=now+gapMs;}
};
}
