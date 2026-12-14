#pragma once
// Included after Runtime and GameHasFocus, inside proxy.cpp's namespace.
struct StickReader {
    vr::TrackedDeviceIndex_t device=vr::k_unTrackedDeviceIndexInvalid;
    int axis=-1;
    bool stateValid=false,buttonsValid=false;
    std::uint64_t buttons=0;
    ULONGLONG nextAxisProbe=0;
    complexvr::Stick last{};
    complexvr::Stick Read(vr::IVRSystem* system,vr::ETrackedControllerRole role,int overrideAxis){
        const auto id=system->GetTrackedDeviceIndexForControllerRole(role);
        if(id>=vr::k_unMaxTrackedDeviceCount||!system->IsTrackedDeviceConnected(id)){
            if(device!=vr::k_unTrackedDeviceIndexInvalid)Log("Controller role=%d disconnected",int(role));
            device=vr::k_unTrackedDeviceIndexInvalid;axis=-1;stateValid=buttonsValid=false;buttons=0;nextAxisProbe=0;return last={};
        }
        const auto now=GetTickCount64();
        if(id!=device||(axis<0&&now>=nextAxisProbe)){
            nextAxisProbe=now+2000;
            device=id;stateValid=false;axis=overrideAxis;
            if(axis<0){
                int fallback=-1;bool unknown0=false;
                for(int i=0;i<5;++i){
                    vr::ETrackedPropertyError e=vr::TrackedProp_Success;
                    const int type=system->GetInt32TrackedDeviceProperty(id,static_cast<vr::ETrackedDeviceProperty>(int(vr::Prop_Axis0Type_Int32)+i),&e);
                    if(i==0)unknown0=e!=vr::TrackedProp_Success||type==vr::k_eControllerAxis_None;
                    if(e!=vr::TrackedProp_Success)continue;
                    if(type==vr::k_eControllerAxis_Joystick){axis=i;break;}
                    if(type==vr::k_eControllerAxis_TrackPad&&fallback<0)fallback=i;
                }
                if(axis<0)axis=fallback>=0?fallback:(unknown0?0:-1);
            }
            Log("Controller role=%d device=%u thumbstick axis=%d",int(role),unsigned(id),axis);
        }
        vr::VRControllerState_t state{};
        buttonsValid=system->GetControllerState(id,&state,static_cast<uint32_t>(sizeof(state)));
        buttons=buttonsValid?state.ulButtonPressed:0;
        bool ok=axis>=0&&axis<5&&buttonsValid;
        complexvr::Stick s{};
        if(ok)s={state.rAxis[axis].x,state.rAxis[axis].y,true};
        ok=complexvr::ValidStick(s);
        if(ok!=stateValid){Log("Controller role=%d state valid=%d",int(role),int(ok));stateValid=ok;}
        return last=ok?s:complexvr::Stick{};
    }
};
// Only target the game's own rendering window. Local key messages do not
// press system-wide keys or affect another foreground application.
constexpr unsigned InteractKey=1u<<4, CtrlKey=1u<<5;
struct GameMoveKeys {
    HWND target=nullptr;
    unsigned held=0;
    unsigned long long events=0;
    const bool systemInput=EnvFlag(L"COMPLEXVR_CONTROLLER_SENDINPUT");
    const bool interactF=EnvFlag(L"COMPLEXVR_INTERACT_F");
    bool OwnWindow(HWND hwnd){DWORD pid=0;return hwnd&&IsWindow(hwnd)&&GetWindowThreadProcessId(hwnd,&pid)&&pid==GetCurrentProcessId();}
    bool Key(unsigned i,bool down){
        const UINT keys[6]={'W','S','A','D',interactF?UINT('F'):UINT('E'),VK_LCONTROL};
        const UINT sc=MapVirtualKeyW(keys[i],MAPVK_VK_TO_VSC);
        const UINT messageKey=i==5?VK_CONTROL:keys[i];
        if(!sc)return false;
        if(systemInput){
            if(down&&!GameHasFocus())return false;
            INPUT event{};event.type=INPUT_KEYBOARD;event.ki.wScan=static_cast<WORD>(sc);
            event.ki.dwFlags=KEYEVENTF_SCANCODE|(down?0:KEYEVENTF_KEYUP);
            return SendInput(1,&event,sizeof(event))==1;
        }
        if(!OwnWindow(target))return !down;
        const LPARAM bits=static_cast<LPARAM>(1u|(sc<<16)|(down?0u:0xc0000000u));
        return PostMessageW(target,down?WM_KEYDOWN:WM_KEYUP,messageKey,bits)!=FALSE;
    }
    void Apply(HWND hwnd,unsigned desired){
        if(!OwnWindow(hwnd)||!GameHasFocus())desired=0;
        if(target!=hwnd){Release();if(held)return;target=hwnd;}
        // Release old directions before pressing any new direction.
        for(unsigned i=0;i<6;++i)if((held&(1u<<i))&&!(desired&(1u<<i))){if(Key(i,false)){held&=~(1u<<i);++events;}}
        if(held&~desired)return;
        for(unsigned i=0;i<6;++i)if(!(held&(1u<<i))&&(desired&(1u<<i))){if(Key(i,true)){held|=1u<<i;++events;}}
    }
    void Release(){for(unsigned i=0;i<6;++i)if(held&(1u<<i)){if(Key(i,false)){held&=~(1u<<i);++events;}}}
    ~GameMoveKeys(){Release();}
};
struct ControllerControls {
    bool enabled=!EnvFlag(L"COMPLEXVR_NO_CONTROLLERS");
    bool active=false;
    const bool headRelative=!EnvFlag(L"COMPLEXVR_BODY_MOVE");
    const bool invertX=EnvFlag(L"COMPLEXVR_INVERT_MOVE_X"),invertY=EnvFlag(L"COMPLEXVR_INVERT_MOVE_Y");
    const int leftAxis=int(EnvNumber(L"COMPLEXVR_LEFT_AXIS",-1,-1,4)),rightAxis=int(EnvNumber(L"COMPLEXVR_RIGHT_AXIS",-1,-1,4));
    StickReader left{},right{};
    complexvr::MoveGate movement{};
    complexvr::RightGestureGate turn{};
    complexvr::ButtonGate interact{};
    complexvr::PhysicalCrouch physical{};
    complexvr::StanceSequencer stance{};
    complexvr::Stance manual=complexvr::Stance::Standing;
    const bool physicalEnabled=!EnvFlag(L"COMPLEXVR_NO_PHYSICAL_CROUCH");
    const int interactButton=int(EnvNumber(L"COMPLEXVR_INTERACT_BUTTON",int(vr::k_EButton_ApplicationMenu),0,63));
    GameMoveKeys keys{};
    double snapYaw=0.;
    unsigned long long snaps=0;
    ULONGLONG lastLog=0;
    ControllerControls(){
        physical.enterDrop=EnvNumber(L"COMPLEXVR_CROUCH_DROP",.28,.15,.60);
        physical.exitDrop=physical.enterDrop*.57;
        stance.crawlMs=static_cast<std::uint64_t>(EnvNumber(L"COMPLEXVR_CRAWL_MS",850,350,2000));
        Log("Controllers enabled=%d, move=%s WASD (%s), right stick 45 degree native snap; F11 toggles",int(enabled),headRelative?"view-relative":"body-relative",keys.systemInput?"SendInput fallback":"local messages");
        Log("Interact right button=%d key=%c; down cycles standing/crouching/crawling; Ctrl tap=%llu ms long=%llu ms; physical crouch=%d drop=%.2f/%.2f m; F5 calibrates upright, F1 syncs standing",interactButton,keys.interactF?'F':'E',static_cast<unsigned long long>(stance.tapMs),static_cast<unsigned long long>(stance.crawlMs),int(physicalEnabled),physical.enterDrop,physical.exitDrop);
    }
    void Calibrate(){physical.Reset();Log("Physical crouch: waiting for stable upright headset height");}
    void SyncStanding(){
        Pause();
        if(keys.held&CtrlKey){Log("F1 standing sync refused: Ctrl release not yet sent");return;}
        stance.SyncStanding(GetTickCount64());manual=complexvr::Stance::Standing;Calibrate();
        Log("F1 stance sync: assuming player is standing; no Ctrl toggle sent");
    }
    void Pause(){
        const bool known=stance.known;
        stance.Pause((keys.held&CtrlKey)!=0);keys.Release();movement.Reset();turn.Reset();interact.Reset();physical.Pause();
        if(known&&!stance.known)Log("Stance input interrupted: state uncertain; stand in game and press F1 to resync");
        if(active){Log("Controller input paused; movement released, sticks must return to neutral");active=false;}
    }
    // Return a new snap before publishing the shared view sample. Both eyes
    // receive the same virtual heading; no changes to IPD or FOV.
    void Poll(vr::IVRSystem* sys,HeadNative& head,bool native,bool safe,const vr::TrackedDevicePose_t& hmd){
        if(!enabled||!safe||!GameHasFocus()||!sys->IsInputAvailable()){Pause();return;}
        const auto hwnd=g_window.load();
        if(!keys.OwnWindow(hwnd)){Pause();return;}
        if(keys.target&&keys.target!=hwnd){Pause();if(keys.held)return;}
        if(!active){active=true;Log("Controller input active; center sticks and release B to arm");}
        auto oldLeft=left.device,oldRight=right.device;
        auto l=left.Read(sys,vr::TrackedControllerRole_LeftHand,leftAxis);
        auto r=right.Read(sys,vr::TrackedControllerRole_RightHand,rightAxis);
        if(oldLeft!=left.device)movement.Reset();
        if(oldRight!=right.device){turn.Reset();interact.Reset();}
        const auto gesture=turn.Step(r);
        if(gesture==complexvr::RightGesture::Down){
            if(stance.known){manual=complexvr::NextStance(manual);Log("Manual stance requested: %s",complexvr::StanceName(manual));}
            else Log("Down gesture ignored: stand in game and press F1 to sync stance");
        }else if(native&&(gesture==complexvr::RightGesture::Left||gesture==complexvr::RightGesture::Right)){
            const int step=gesture==complexvr::RightGesture::Right?1:-1;
            snapYaw=complexvr::WrapDegrees(snapYaw+step*45.);
            head.Snap(snapYaw);++snaps;
            Log("Snap turn %s 45 degrees; virtual yaw=%.1f",step>0?"right":"left",snapYaw);
        }
        if(invertX)l.x=-l.x;
        if(invertY)l.y=-l.y;
        // The native render view rotates independently from the UE player
        // controller. Express the desired movement in its unmodified basis.
        const double yaw=native?(snapYaw+(headRelative?complexvr::Heading(head.sample.relative):0.)):0.;
        const auto now=GetTickCount64();
        const bool wasCalibrated=physical.calibrated,wasCrouched=physical.crouched;
        const bool poseValid=hmd.bPoseIsValid&&hmd.bDeviceIsConnected&&hmd.eTrackingResult==vr::TrackingResult_Running_OK;
        const bool crouch=physicalEnabled&&physical.Step(poseValid,hmd.mDeviceToAbsoluteTracking.m[1][3],now);
        if(!wasCalibrated&&physical.calibrated)Log("Physical crouch baseline calibrated %.3f m",physical.baseline);
        if(wasCrouched!=physical.crouched)Log("Physical crouch=%d height=%.3f baseline=%.3f m",int(crouch),physical.lastHeight,physical.baseline);
        const bool use=interact.Step(right.buttonsValid,(right.buttons&(std::uint64_t(1)<<interactButton))!=0);
        const auto desired=complexvr::EffectiveStance(manual,crouch);
        unsigned mask=movement.Step(l,yaw);
        if(use)mask|=InteractKey;
        if(stance.WantCtrl(desired,now))mask|=CtrlKey;
        keys.Apply(hwnd,mask);
        const bool known=stance.known;
        if(stance.Observe((keys.held&CtrlKey)!=0,GetTickCount64()))Log("Stance key pulse delivered; assumed=%s (no engine readback)",complexvr::StanceName(stance.assumed));
        if(known&&!stance.known)Log("Stance input interrupted: stand in game and press F1 to resync");
        if(now-lastLog>=2000){lastLog=now;Log("Controller L valid=%d axis=(%.3f,%.3f) R valid=%d axis=(%.3f,%.3f) buttons=%llx B=%d keys=%u events=%llu snaps=%llu view-relative yaw=%.1f; stance manual=%s assumed=%s known=%d physical=%d height=%.3f baseline=%.3f",int(l.valid),l.x,l.y,int(r.valid),r.x,r.y,static_cast<unsigned long long>(right.buttons),int(use),keys.held,keys.events,snaps,yaw,complexvr::StanceName(manual),complexvr::StanceName(stance.assumed),int(stance.known),int(crouch),physical.lastHeight,physical.baseline);}
    }
};
