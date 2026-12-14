// Complex Expedition Standalone Alpha 3j -- adjustable constant view magnification, pose-tagged submission, clean camera effects.
// No UEVR. Guarded native stereo view and projection hooks, legacy mouse fallback.
#include <windows.h>
#include <dxgi1_6.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <openvr.h>
#include <atomic>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>
#include <string>
#include <utility>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <cwchar>
#include "vr_math.h"
#include "native_head.h"
#include "controller_math.h"
#include "stance_math.h"

using Microsoft::WRL::ComPtr;
using complexvr::Frustum;
namespace {
HMODULE g_self = nullptr;
INIT_ONCE g_realOnce = INIT_ONCE_STATIC_INIT;
HMODULE g_real = nullptr;
std::atomic<bool> g_started{false}, g_requested{false}, g_ready{false};
std::atomic<HWND> g_window{nullptr};
std::atomic<ULONGLONG> g_firstFrameTick{0},g_lastPresentTick{0};
std::atomic<bool> g_loggedPresent{false};
bool EnvFlag(const wchar_t* key){wchar_t v[8]{};return GetEnvironmentVariableW(key,v,_countof(v))==1&&v[0]==L'1';}
double EnvNumber(const wchar_t* key,double def,double lo,double hi){
    wchar_t v[64]{};DWORD n=GetEnvironmentVariableW(key,v,_countof(v));if(!n||n>=_countof(v))return def;
    wchar_t* end=nullptr;double x=std::wcstod(v,&end);
    return end!=v&&*end==0&&std::isfinite(x)?std::clamp(x,lo,hi):def;
}
void EnsureWorker();
void MaybeProbe(ULONGLONG workerStart);
std::atomic<unsigned long long> g_frames{0}, g_copies{0}, g_skips{0};
std::atomic<bool> g_loggedD3D12{false};
SRWLOCK g_logLock = SRWLOCK_INIT;

std::wstring ModuleDirectory(HMODULE mod) {
    wchar_t p[32768]{};
    DWORD n = GetModuleFileNameW(mod, p, static_cast<DWORD>(_countof(p)));
    if (!n || n >= _countof(p)) return {};
    std::wstring s(p, n);
    auto i = s.find_last_of(L"\\/");
    return i == std::wstring::npos ? L"" : s.substr(0, i + 1);
}
void Log(const char* fmt, ...) {
    char msg[1200]{}, line[1500]{};
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    SYSTEMTIME t{}; GetLocalTime(&t);
    snprintf(line, sizeof(line), "%02u:%02u:%02u.%03u pid=%lu tid=%lu %s\r\n",
        t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,GetCurrentProcessId(),GetCurrentThreadId(),msg);
    OutputDebugStringA(line);
    wchar_t temp[MAX_PATH+1]{};
    DWORD n=GetTempPathW(_countof(temp),temp);
    if (!n || n >= _countof(temp)) return;
    std::wstring path=std::wstring(temp)+L"TheComplexExpeditionVR_Alpha3j.log";
    AcquireSRWLockExclusive(&g_logLock);
    HANDLE h=CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if(h!=INVALID_HANDLE_VALUE){ DWORD written=0; WriteFile(h,line,static_cast<DWORD>(strlen(line)),&written,nullptr); CloseHandle(h); }
    ReleaseSRWLockExclusive(&g_logLock);
}
BOOL CALLBACK InitReal(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t sys[MAX_PATH+1]{};
    UINT n=GetSystemDirectoryW(sys,_countof(sys));
    if(n && n<_countof(sys)) {
        std::wstring p=std::wstring(sys)+L"\\dxgi.dll";
        g_real=LoadLibraryExW(p.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(g_real==g_self) g_real=nullptr;
    }
    Log("Alpha3j standalone proxy loaded, system DXGI=%p (UEVR not used)",g_real);
    return TRUE;
}
template<class T> T Real(const char* name) {
    InitOnceExecuteOnce(&g_realOnce,InitReal,nullptr,nullptr);
    // Start even if the game only uses a forwarded DXGI export, bypassing our factory hooks.
    EnsureWorker();
    return g_real ? reinterpret_cast<T>(GetProcAddress(g_real,name)) : nullptr;
}

// Shared vtable slots are patched only once and their original values retained.
struct Hook { void** table; unsigned slot; void* original; };
SRWLOCK g_hooksLock=SRWLOCK_INIT;
std::vector<Hook>& Hooks() { static auto* h=new std::vector<Hook>(); return *h; }
bool Patch(void* object,unsigned slot,void* replacement) {
    if(!object) return false;
    void** table=*reinterpret_cast<void***>(object);
    AcquireSRWLockExclusive(&g_hooksLock);
    auto& hooks=Hooks();
    for(auto& h:hooks) if(h.table==table&&h.slot==slot){ReleaseSRWLockExclusive(&g_hooksLock);return true;}
    if(table[slot]==replacement){ReleaseSRWLockExclusive(&g_hooksLock);return false;}
    // Record before publishing the pointer so a concurrent caller has an original.
    try { hooks.push_back({table,slot,table[slot]}); } catch(...) { ReleaseSRWLockExclusive(&g_hooksLock); return false; }
    DWORD protection=0;
    if(!VirtualProtect(&table[slot],sizeof(void*),PAGE_READWRITE,&protection)){
        hooks.pop_back(); ReleaseSRWLockExclusive(&g_hooksLock); Log("Hook patch failed slot=%u error=%lu",slot,GetLastError()); return false;
    }
    InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(&table[slot]),replacement);
    DWORD ignored=0; VirtualProtect(&table[slot],sizeof(void*),protection,&ignored);
    ReleaseSRWLockExclusive(&g_hooksLock);
    Log("Hook installed: vtable=%p slot=%u",table,slot);
    return true;
}
template<class T> T Original(void* object,unsigned slot) {
    void** table=*reinterpret_cast<void***>(object);
    T result=nullptr;
    AcquireSRWLockShared(&g_hooksLock);
    for(auto& h:Hooks()) if(h.table==table&&h.slot==slot){result=reinterpret_cast<T>(h.original);break;}
    ReleaseSRWLockShared(&g_hooksLock);
    return result;
}

// Static analysis of the uploaded UE 5.2.1 PE (SHA256 in Setup.ps1):
// emulatestereo branch creates a device with this vtable. Slot 8 halves
// the viewport and uses 0/1 eye parity; slot 12 writes a 128-byte double
// FMatrix via the MSVC hidden return pointer. No guessed camera offsets.
// The launcher enables this only for the exact EXE hash; verify the
// live PE and original method addresses/prologues again before patching.
using NativeProjectionFn=void*(__fastcall*)(void*,void*,int);
std::atomic<NativeProjectionFn> g_nativeOriginal{nullptr};
std::atomic<bool> g_nativeActive{false};
std::atomic<unsigned> g_nativeMask{0};
std::atomic<double> g_nativeFovScale{complexvr::kDefaultFovScale};
std::atomic<unsigned> g_projectionCalls[2]{};
std::atomic<unsigned> g_projectionRejected{0};
// A generation tracks FOV adjustments; each eye logs its actual updated matrix.
std::atomic<unsigned> g_projectionGeneration{1};
std::atomic<unsigned> g_projectionLoggedGeneration[2]{};
SRWLOCK g_nativeLock=SRWLOCK_INIT;
Frustum g_nativeFrusta[2]{};
complexvr::Coverage g_sourceCoverage{};
void* __fastcall NativeProjectionHook(void* self,void* out,int index){
    auto original=g_nativeOriginal.load();
    if(!original)return out;
    void* ret=original(self,out,index);
    if(!out||index<0||index>1||!g_nativeActive.load())return ret;
    AcquireSRWLockShared(&g_nativeLock);
    Frustum f=g_nativeFrusta[index];
    const auto sourceCoverage=g_sourceCoverage;
    ReleaseSRWLockShared(&g_nativeLock);
    if(!complexvr::Valid(f))return ret;
    auto* m=static_cast<double*>(out);
    // Check the original reversed-Z perspective shape before changing it.
    if(!std::isfinite(m[0])||!std::isfinite(m[5])||!std::isfinite(m[8])||!std::isfinite(m[9])||m[0]<=0||m[5]<=0||
        std::abs(m[11]-1.0)>0.00001||m[15]!=0.0){
        if(g_projectionRejected.fetch_add(1)==0)Log("Native projection rejected original matrix eye=%d M00=%.5f M11=%.5f M23=%.5f M33=%.5f",index,m[0],m[5],m[11],m[15]);
        return ret;
    }
    const auto generation=g_projectionGeneration.load();
    const double scale=g_nativeFovScale.load();
    auto p=complexvr::CommonSourceProjection(sourceCoverage);
    const auto originalFov=complexvr::ProjectionFov({m[0],m[5],m[8],m[9]});
    m[0]=p.sx;m[5]=p.sy;m[8]=p.cx;m[9]=p.cy;
    ++g_projectionCalls[index];
    unsigned bit=1u<<unsigned(index);
    g_nativeMask.fetch_or(bit);
    if(g_projectionLoggedGeneration[index].exchange(generation)!=generation){
        const auto actual=complexvr::ProjectionFov(p);
        Log("Common centered UE projection eye=%d scale=%.3f original H/V=%.2f/%.2f deg source H/V=%.2f/%.2f deg sx=%.5f sy=%.5f cx=%.5f cy=%.5f",index,scale,originalFov.horizontal,originalFov.vertical,actual.horizontal,actual.vertical,p.sx,p.sy,p.cx,p.cy);
    }
    return ret;
}
bool InstallNativeProjection(const Frustum (&frusta)[2],complexvr::Coverage coverage){
    if(!EnvFlag(L"COMPLEXVR_NATIVE_PROJECTION"))return false;
    if(!g_nativeOriginal.load()){
        auto* base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
        if(!base)return false;
        auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<64||dos->e_lfanew>4096)return false;
        auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
        constexpr size_t tableRva=0x5abd048,projRva=0x4052b10,rectRva=0x403eb20,offsetRva=0x4040500;
        if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||
            nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||nt->OptionalHeader.SizeOfImage<tableRva+160){Log("Native projection refused: PE layout mismatch");return false;}
        auto** table=reinterpret_cast<void**>(base+tableRva);
        constexpr unsigned char projectionBytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0xf3,0x0f,0x10,0x41,0x08,0x48,0x8b,0xfa};
        if(table[8]!=base+rectRva||table[11]!=base+offsetRva||table[12]!=base+projRva||
            std::memcmp(base+projRva,projectionBytes,sizeof(projectionBytes))!=0){Log("Native projection refused: exact-build vtable/signature mismatch");return false;}
        DWORD protect=0;
        if(!VirtualProtect(&table[12],sizeof(void*),PAGE_READWRITE,&protect)){Log("Native projection VirtualProtect failed: %lu",GetLastError());return false;}
        g_nativeOriginal.store(reinterpret_cast<NativeProjectionFn>(table[12]));
        InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(&table[12]),reinterpret_cast<void*>(&NativeProjectionHook));
        DWORD old=0;VirtualProtect(&table[12],sizeof(void*),protect,&old);
        Log("Exact-build UE stereo projection vtable hook installed; waiting for eye calls");
    }
    AcquireSRWLockExclusive(&g_nativeLock);g_nativeFrusta[0]=frusta[0];g_nativeFrusta[1]=frusta[1];g_sourceCoverage=coverage;ReleaseSRWLockExclusive(&g_nativeLock);
    g_nativeMask=0;g_projectionCalls[0]=0;g_projectionCalls[1]=0;g_projectionRejected=0;
    ++g_projectionGeneration;g_nativeActive=true;return true;
}
// Experimental UE 5.2.1 stereo view hook. The exact shipping binary's slot 11
// reads a three-double rotator and writes three-double view location. Its x64
// ABI matches IStereoRendering::CalculateStereoViewOffset. Do not reuse RVAs
// on another game build. Never write the player controller or EXE on disk.
using NativeViewFn=void(__fastcall*)(void*,int,double*,float,double*);
std::atomic<NativeViewFn> g_viewOriginal{nullptr};
SRWLOCK g_viewLock=SRWLOCK_INIT;
complexvr::ViewSample g_viewSample{};
complexvr::CompletedPose g_completedPose{};
std::atomic<unsigned> g_viewMask{0};
std::atomic<unsigned long long> g_viewCalls{0};
// Session/pose-mode epoch invalidates frames captured before recenter or IPD changes.
std::atomic<std::uint64_t> g_viewEpoch{1};
std::atomic<std::uint64_t> g_completedViewEpoch{0};
std::atomic<unsigned long long> g_pairs{0};
void PublishView(const complexvr::ViewSample& sample){
    AcquireSRWLockExclusive(&g_viewLock);g_viewSample=sample;ReleaseSRWLockExclusive(&g_viewLock);
}
void DisableView(){
    AcquireSRWLockExclusive(&g_viewLock);g_viewSample={};g_completedPose={};ReleaseSRWLockExclusive(&g_viewLock);
    g_completedViewEpoch=0;
}
void PublishCompletedPose(const complexvr::ViewSample& sample,unsigned long long pair){
    const auto completed=complexvr::CompletePose(sample,pair,GetTickCount64());
    AcquireSRWLockExclusive(&g_viewLock);
    if(completed.pose.valid&&completed.epoch==g_viewEpoch.load()&&
        (!g_completedPose.pose.valid||completed.pair>g_completedPose.pair))g_completedPose=completed;
    ReleaseSRWLockExclusive(&g_viewLock);
}
complexvr::CompletedPose ReadCompletedPose(){
    AcquireSRWLockShared(&g_viewLock);auto p=g_completedPose;ReleaseSRWLockShared(&g_viewLock);return p;
}
void __fastcall NativeViewHook(void* self,int index,double* rotation,float worldScale,double* location){
    auto original=g_viewOriginal.load();if(!original)return;
    if(index<0||index>1||!rotation||!location||!std::isfinite(worldScale)||worldScale<1.f||worldScale>10000.f){original(self,index,rotation,worldScale,location);return;}
    for(int i=0;i<3;++i)if(!std::isfinite(rotation[i])||std::abs(rotation[i])>1e6||!std::isfinite(location[i])){original(self,index,rotation,worldScale,location);return;}
    AcquireSRWLockShared(&g_viewLock);auto sample=g_viewSample;ReleaseSRWLockShared(&g_viewLock);
    thread_local complexvr::EyePairLatch latch;
    sample=latch.Read(sample,unsigned(index),GetTickCount64(),rotation[1],{location[0],location[1],location[2]},worldScale);
    if(!sample.active){original(self,index,rotation,worldScale,location);return;}
    // Keep the game heading, use the physical headset for pitch/roll and
    // relative yaw (Portal upright camera approach). Render view only.
    auto basis=complexvr::RotateYaw(sample.relative,latch.baseYaw+sample.snapYaw);
    auto rot=complexvr::ToRotator(basis);
    auto off=complexvr::EyeOffset(basis,sample.eyes[index],latch.units);
    rotation[0]=rot.pitch;rotation[1]=rot.yaw;rotation[2]=rot.roll;
    // Both eyes originate at the same latched unshifted game camera.
    // Never retain an independently moved eye center or add the engine's fake IPD.
    location[0]=latch.center.x+off.x;location[1]=latch.center.y+off.y;location[2]=latch.center.z+off.z;
    ++g_viewCalls;
    if(latch.mask==3){
        g_completedViewEpoch.store(sample.epoch);const auto pair=++g_pairs;
        PublishCompletedPose(sample,pair);
        if(pair==1||pair%240==0){
            const auto left=complexvr::EyeOffset(basis,sample.eyes[0],latch.units);
            const auto right=complexvr::EyeOffset(basis,sample.eyes[1],latch.units);
            Log("View pair=%llu pose=%llu epoch=%llu center=(%.3f,%.3f,%.3f) angles=(%.2f,%.2f,%.2f) units/m=%.2f separation=%.4f UE units L=(%.4f,%.4f,%.4f) R=(%.4f,%.4f,%.4f)",pair,static_cast<unsigned long long>(sample.sequence),static_cast<unsigned long long>(sample.epoch),latch.center.x,latch.center.y,latch.center.z,rot.pitch,rot.yaw,rot.roll,latch.units,std::sqrt((right.x-left.x)*(right.x-left.x)+(right.y-left.y)*(right.y-left.y)+(right.z-left.z)*(right.z-left.z)),left.x,left.y,left.z,right.x,right.y,right.z);
        }
    }
    unsigned bit=1u<<unsigned(index);
    if(!(g_viewMask.fetch_or(bit)&bit))Log("Native view applied eye=%d pitch=%.2f yaw=%.2f roll=%.2f eye offset=(%.3f,%.3f,%.3f) worldScale=%.2f",index,rot.pitch,rot.yaw,rot.roll,off.x,off.y,off.z,worldScale);
}
bool InstallNativeView(){
    if(!EnvFlag(L"COMPLEXVR_NATIVE_VIEW"))return false;
    if(g_viewOriginal.load())return true;
    auto* base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));if(!base)return false;
    auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<64||dos->e_lfanew>4096)return false;
    auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    constexpr size_t tableRva=0x5abd048,offsetRva=0x4040500,rectRva=0x403eb20;
    if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||nt->OptionalHeader.SizeOfImage!=0x0700f000)return false;
    auto** table=reinterpret_cast<void**>(base+tableRva);
    constexpr unsigned char sig[]={0x48,0x8b,0xc4,0x48,0x89,0x68,0x10,0x48,0x89,0x70,0x18,0x57,0x48,0x83,0xec,0x70,0x0f,0x29,0x70,0xe8,0x49,0x8b,0xf0};
    if(table[8]!=base+rectRva||table[11]!=base+offsetRva||std::memcmp(base+offsetRva,sig,sizeof(sig))!=0){Log("Native view refused: exact-build signature mismatch");return false;}
    DWORD protect=0;if(!VirtualProtect(&table[11],sizeof(void*),PAGE_READWRITE,&protect)){Log("Native view VirtualProtect failed: %lu",GetLastError());return false;}
    g_viewOriginal.store(reinterpret_cast<NativeViewFn>(table[11]));
    InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(&table[11]),reinterpret_cast<void*>(&NativeViewHook));
    DWORD ignored=0;VirtualProtect(&table[11],sizeof(void*),protect,&ignored);
    Log("Exact-build UE stereo view offset hook installed; awaiting confirmed stereo and compositor poses");return true;
}
struct HeadNative {
    complexvr::NativeHeadPose tracker{};complexvr::ViewSample sample{};
    bool enabled=true; unsigned long long accepted=0,rejected=0;
    void Invalidate(){sample.active=false;sample.epoch=g_viewEpoch.fetch_add(1)+1;DisableView();}
    void Reset(){tracker.Reset();Invalidate();}
    bool Update(const vr::TrackedDevicePose_t& p){
        if(!enabled||!p.bPoseIsValid||!p.bDeviceIsConnected||p.eTrackingResult!=vr::TrackingResult_Running_OK)return false;
        const auto now=GetTickCount64();
        if(!tracker.Update(p.mDeviceToAbsoluteTracking.m,static_cast<unsigned>(now),sample.relative)){++rejected;return false;}
        sample.pose=complexvr::StampPose(p.mDeviceToAbsoluteTracking.m,now);
        sample.active=true;sample.sequence=++accepted;PublishView(sample);return true;
    }
    void Snap(double yaw){
        // Increment the existing stereo epoch, but retain the pose and center.
        // Both eyes latch the new snap from the same sample; no one-eye turn.
        sample.snapYaw=yaw;sample.epoch=g_viewEpoch.fetch_add(1)+1;
        PublishView(sample);
    }
};
struct Bridge {
    ComPtr<ID3D11Device> sourceDevice;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D11Texture2D> shared;
    ComPtr<IDXGIKeyedMutex> mutex;
    HANDLE handle=nullptr; // Legacy DXGI shared handle; do not CloseHandle.
    UINT width=0,height=0;
    DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    std::atomic<bool> calibrated{false};
    std::atomic<std::uint64_t> viewEpoch{0};
    std::mutex poseLock;
    complexvr::FramePoseTag poseTag{};
};
struct SharedState { std::mutex lock; std::shared_ptr<Bridge> bridge; };
SharedState& State(){ static auto* s=new SharedState(); return *s; }
DXGI_FORMAT TypedFormat(DXGI_FORMAT f){
    switch(f){
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}
std::shared_ptr<Bridge> MakeBridge(ID3D11Device* dev,const D3D11_TEXTURE2D_DESC& source,DXGI_FORMAT fmt){
    auto b=std::make_shared<Bridge>(); b->sourceDevice=dev; b->width=source.Width; b->height=source.Height; b->format=fmt;
    ComPtr<IDXGIDevice> dx;
    HRESULT hr=dev->QueryInterface(IID_PPV_ARGS(dx.GetAddressOf()));
    if(SUCCEEDED(hr)) hr=dx->GetAdapter(b->adapter.GetAddressOf());
    if(FAILED(hr)){Log("GetAdapter failed hr=%08lx",hr);return {};}
    D3D11_TEXTURE2D_DESC d{}; d.Width=b->width;d.Height=b->height;d.MipLevels=1;d.ArraySize=1;d.Format=fmt;
    d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_DEFAULT;d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    d.MiscFlags=D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    hr=dev->CreateTexture2D(&d,nullptr,b->shared.GetAddressOf());
    if(SUCCEEDED(hr)) hr=b->shared.As(&b->mutex);
    ComPtr<IDXGIResource> r;
    if(SUCCEEDED(hr)) hr=b->shared.As(&r);
    if(SUCCEEDED(hr)) hr=r->GetSharedHandle(&b->handle);
    if(FAILED(hr)||!b->handle){Log("Create shared bridge failed hr=%08lx",hr);return {};}
    Log("Capture bridge ready %ux%u DXGI format=%u (source=%u)",b->width,b->height,unsigned(fmt),unsigned(source.Format));
    return b;
}

// OpenVR is loaded only on the worker, independently of the first usable Present. Runtime failure cannot cause
// a missing-import error when the game loads this DXGI proxy.
struct Runtime {
    complexvr::Vec3 eyeOffsets[2]{};
    HMODULE dll=nullptr;
    decltype(&vr::VR_ShutdownInternal) shutdown=nullptr;
    vr::IVRSystem* system=nullptr;
    vr::IVRCompositor* compositor=nullptr;
    bool initialized=false;
    uint32_t recommendedW=0,recommendedH=0;
    Frustum frusta[2]{};
    bool Init(){
        auto path=ModuleDirectory(g_self)+L"openvr_api.dll";
        dll=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!dll){Log("OpenVR DLL load failed error=%lu",GetLastError());return false;}
        auto init=reinterpret_cast<decltype(&vr::VR_InitInternal2)>(GetProcAddress(dll,"VR_InitInternal2"));
        auto get=reinterpret_cast<decltype(&vr::VR_GetGenericInterface)>(GetProcAddress(dll,"VR_GetGenericInterface"));
        shutdown=reinterpret_cast<decltype(shutdown)>(GetProcAddress(dll,"VR_ShutdownInternal"));
        if(!init||!get||!shutdown){Log("OpenVR SDK exports missing");return false;}
        vr::EVRInitError e=vr::VRInitError_None;
        Log("Calling VR_InitInternal2 (worker thread)");
        init(&e,vr::VRApplication_Scene,nullptr);
        if(e!=vr::VRInitError_None){
            auto describe=reinterpret_cast<decltype(&vr::VR_GetVRInitErrorAsEnglishDescription)>(GetProcAddress(dll,"VR_GetVRInitErrorAsEnglishDescription"));
            Log("VR_Init failed error=%d (%s)",int(e),describe?describe(e):"no description");return false;
        }
        initialized=true;
        system=static_cast<vr::IVRSystem*>(get(vr::IVRSystem_Version,&e));
        if(!system||e!=vr::VRInitError_None){Log("IVRSystem failed error=%d",int(e));return false;}
        compositor=static_cast<vr::IVRCompositor*>(get(vr::IVRCompositor_Version,&e));
        if(!compositor||e!=vr::VRInitError_None){Log("IVRCompositor failed error=%d",int(e));return false;}
        compositor->SetTrackingSpace(vr::TrackingUniverseStanding);
        system->GetRecommendedRenderTargetSize(&recommendedW,&recommendedH);
        for(unsigned i=0;i<2;++i){
            auto& f=frusta[i];system->GetProjectionRaw(i?vr::Eye_Right:vr::Eye_Left,&f.left,&f.right,&f.top,&f.bottom);
            if(!complexvr::Valid(f)){Log("Invalid runtime projection for eye=%u",i);return false;}
            Log("Eye %u projection L=%.5f R=%.5f T=%.5f B=%.5f",i,f.left,f.right,f.top,f.bottom);
        }
        auto left=system->GetEyeToHeadTransform(vr::Eye_Left),right=system->GetEyeToHeadTransform(vr::Eye_Right);
        eyeOffsets[0]={left.m[0][3],left.m[1][3],left.m[2][3]};
        eyeOffsets[1]={right.m[0][3],right.m[1][3],right.m[2][3]};
        Log("Runtime eye offsets X=(%.4f,%.4f) meters; measured IPD=%.2f mm",left.m[0][3],right.m[0][3],(right.m[0][3]-left.m[0][3])*1000.0);
        int32_t adapter=-1; system->GetDXGIOutputInfo(&adapter);
        Log("OpenVR ready: recommended eye=%ux%u adapter index=%d HMDconnected=%d",recommendedW,recommendedH,adapter,int(system->IsTrackedDeviceConnected(vr::k_unTrackedDeviceIndex_Hmd)));
        return true;
    }
    ~Runtime(){ if(initialized&&shutdown) shutdown(); if(dll) FreeLibrary(dll); }
};
// Shared backbuffer remains in its original format. The private receiver
// renders both distinct eye textures using a full-screen projection shader.
constexpr char kConvertShader[] = R"HLSL(
Texture2D<float4> Source : register(t0);
SamplerState LinearClamp : register(s0);
cbuffer EyeConfig : register(b0) {
    float4 uvTransform;
    float4 uvClamp;
    float2 targetSize;
    float2 padding;
};
float4 VS(uint id : SV_VertexID) : SV_Position {
    float2 p = float2((id == 1) ? 3.0 : -1.0, (id == 2) ? -3.0 : 1.0);
    return float4(p, 0.0, 1.0);
}
float4 PS(float4 pos : SV_Position) : SV_Target {
    float2 uv = pos.xy / targetSize;
    uv = clamp(uv * uvTransform.xy + uvTransform.zw, uvClamp.xy, uvClamp.zw);
    float3 rgb = Source.SampleLevel(LinearClamp, uv, 0).rgb;
    return float4(saturate(rgb), 1.0);
}
)HLSL";
struct EyeConstants {float sx,sy,bx,by,loX,loY,hiX,hiY,w,h,pad0,pad1;};
static_assert(sizeof(EyeConstants)==48,"HLSL constant buffer layout");
struct Receiver {
    std::shared_ptr<Bridge> bridge;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Texture2D> shared, frame, output[2];
    ComPtr<IDXGIKeyedMutex> mutex;
    ComPtr<ID3D11ShaderResourceView> sourceView;
    ComPtr<ID3D11RenderTargetView> outputView[2];
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11RasterizerState> rasterizer;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Buffer> constants;
    bool haveFrame=false,dirty=false,calibrated=false,haveOutput=false;
    std::uint64_t viewEpoch=0;
    complexvr::FramePoseTag poseTag{};
    unsigned eyeW=0,eyeH=0;
    bool Compile(const char* entry,const char* profile,ComPtr<ID3DBlob>& code){
        static HMODULE compiler=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto compile=compiler?reinterpret_cast<decltype(&D3DCompile)>(GetProcAddress(compiler,"D3DCompile")):nullptr;
        if(!compile){Log("System d3dcompiler_47.dll unavailable");return false;}
        ComPtr<ID3DBlob> errors;
        HRESULT hr=compile(kConvertShader,sizeof(kConvertShader)-1,"ComplexVRProjection",nullptr,nullptr,
            entry,profile,D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
            code.GetAddressOf(),errors.GetAddressOf());
        if(FAILED(hr))Log("Eye shader compile %s failed hr=%08lx: %s",entry,hr,
                errors?static_cast<const char*>(errors->GetBufferPointer()):"no compiler message");
        return SUCCEEDED(hr);
    }
    bool Init(const std::shared_ptr<Bridge>& b,unsigned w,unsigned h){
        bridge=b;eyeW=w;eyeH=h;
        HMODULE d3d=GetModuleHandleW(L"d3d11.dll");
        auto create=d3d?reinterpret_cast<decltype(&D3D11CreateDevice)>(GetProcAddress(d3d,"D3D11CreateDevice")):nullptr;
        if(!create){Log("D3D11CreateDevice unavailable");return false;}
        HRESULT hr=create(b->adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,dev.GetAddressOf(),nullptr,ctx.GetAddressOf());
        if(FAILED(hr)){Log("Receiver CreateDevice failed hr=%08lx",hr);return false;}
        hr=dev->OpenSharedResource(b->handle,IID_PPV_ARGS(shared.GetAddressOf()));
        if(FAILED(hr)){Log("Receiver OpenSharedResource failed format=%u hr=%08lx",unsigned(b->format),hr);return false;}
        hr=shared.As(&mutex);
        if(FAILED(hr)){Log("Receiver keyed mutex unavailable hr=%08lx",hr);return false;}
        // Copy first to a private unkeyed texture so calibration can redraw the
        // previous frame without touching a producer-owned resource.
        D3D11_TEXTURE2D_DESC d{};shared->GetDesc(&d);
        d.MiscFlags=0;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        hr=dev->CreateTexture2D(&d,nullptr,frame.GetAddressOf());
        if(SUCCEEDED(hr))hr=dev->CreateShaderResourceView(frame.Get(),nullptr,sourceView.GetAddressOf());
        d.Width=w;d.Height=h;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;d.MiscFlags=D3D11_RESOURCE_MISC_SHARED;
        for(unsigned i=0;i<2&&SUCCEEDED(hr);++i){
            hr=dev->CreateTexture2D(&d,nullptr,output[i].GetAddressOf());
            if(SUCCEEDED(hr))hr=dev->CreateRenderTargetView(output[i].Get(),nullptr,outputView[i].GetAddressOf());
        }
        if(FAILED(hr)){Log("Eye textures setup failed hr=%08lx",hr);return false;}
        ComPtr<ID3DBlob> vc,pc;
        if(!Compile("VS","vs_4_0",vc)||!Compile("PS","ps_4_0",pc))return false;
        hr=dev->CreateVertexShader(vc->GetBufferPointer(),vc->GetBufferSize(),nullptr,vs.GetAddressOf());
        if(SUCCEEDED(hr))hr=dev->CreatePixelShader(pc->GetBufferPointer(),pc->GetBufferSize(),nullptr,ps.GetAddressOf());
        D3D11_RASTERIZER_DESC rd{};rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;
        if(SUCCEEDED(hr))hr=dev->CreateRasterizerState(&rd,rasterizer.GetAddressOf());
        D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc=D3D11_COMPARISON_NEVER;sd.MaxAnisotropy=1;sd.MaxLOD=D3D11_FLOAT32_MAX;
        if(SUCCEEDED(hr))hr=dev->CreateSamplerState(&sd,sampler.GetAddressOf());
        D3D11_BUFFER_DESC cb{};cb.ByteWidth=sizeof(EyeConstants);cb.Usage=D3D11_USAGE_DEFAULT;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        if(SUCCEEDED(hr))hr=dev->CreateBuffer(&cb,nullptr,constants.GetAddressOf());
        if(FAILED(hr)){Log("Eye shader setup failed hr=%08lx",hr);return false;}
        Log("Eye receiver ready source=%ux%u format=%u output=%ux%u per eye RGBA8",b->width,b->height,unsigned(b->format),w,h);
        if(EnvFlag(L"COMPLEXVR_STEREO")&&(b->width!=2*w||b->height!=h))Log("Actual source per eye=%ux%u; output %ux%u (resampling, not native source resolution)",b->width/2,b->height,w,h);
        return true;
    }
    void Receive(){
        HRESULT hr=mutex->AcquireSync(1,0);
        if(hr==S_OK){
            ctx->CopyResource(frame.Get(),shared.Get());ctx->Flush();
            calibrated=bridge->calibrated.load();viewEpoch=bridge->viewEpoch.load();
            {std::lock_guard<std::mutex> l(bridge->poseLock);poseTag=bridge->poseTag;}
            HRESULT rel=mutex->ReleaseSync(0);
            if(FAILED(rel)){Log("Receiver ReleaseSync failed hr=%08lx",rel);g_requested=false;return;}
            if(!haveFrame)Log("First receiver frame ready; original 10-bit path supported");
            haveFrame=true;dirty=true;
        }else if(hr==WAIT_ABANDONED){Log("Receiver keyed mutex abandoned");g_requested=false;}
    }
    void RenderEyes(const Frustum (&frusta)[2],bool sbs,complexvr::Coverage coverage,bool sharedCenter,float viewScale){
        D3D11_VIEWPORT vp{};vp.Width=float(eyeW);vp.Height=float(eyeH);vp.MaxDepth=1.f;
        auto* srv=sourceView.Get();auto* smp=sampler.Get();auto* cb=constants.Get();
        ctx->RSSetState(rasterizer.Get());ctx->RSSetViewports(1,&vp);
        ctx->IASetInputLayout(nullptr);ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->PSSetShaderResources(0,1,&srv);ctx->PSSetSamplers(0,1,&smp);ctx->PSSetConstantBuffers(0,1,&cb);
        for(unsigned i=0;i<2;++i){
            // Map headset rays into the common, symmetric source camera.
            // Zero-depth diagnostic deliberately uses the same source view for
            // both outputs, while preserving each eye's optical ray mapping.
            const unsigned sourceEye=sharedCenter?0u:i;
            auto u=sbs?complexvr::CommonSourceEyeUV(frusta[i],coverage,sourceEye,bridge->width,bridge->height,viewScale):
                complexvr::EyeUV(frusta,i,i,false,bridge->width,bridge->height,0.f,1.f);
            EyeConstants c{u.sx,u.sy,u.bx,u.by,u.loX,u.loY,u.hiX,u.hiY,float(eyeW),float(eyeH),0,0};
            ctx->UpdateSubresource(constants.Get(),0,nullptr,&c,0,0);
            auto* rt=outputView[i].Get();ctx->OMSetRenderTargets(1,&rt,nullptr);ctx->Draw(3,0);
        }
        ID3D11ShaderResourceView* nullSrv=nullptr;ctx->PSSetShaderResources(0,1,&nullSrv);ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->Flush();dirty=false;haveOutput=true;
    }
    // F12 only: save source and actual last generated output textures.
    void SaveTexture(ID3D11Texture2D* texture,const wchar_t* name){
        if(!texture)return;
        D3D11_TEXTURE2D_DESC d{};texture->GetDesc(&d);d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.BindFlags=0;d.MiscFlags=0;
        ComPtr<ID3D11Texture2D> staging;HRESULT hr=dev->CreateTexture2D(&d,nullptr,staging.GetAddressOf());
        if(FAILED(hr)){Log("Source screenshot create failed %08lx",hr);return;}
        ctx->CopyResource(staging.Get(),texture);D3D11_MAPPED_SUBRESOURCE map{};
        hr=ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&map);if(FAILED(hr)){Log("Source screenshot map failed %08lx",hr);return;}
        wchar_t temp[MAX_PATH+1]{};DWORD n=GetTempPathW(_countof(temp),temp);
        FILE* file=nullptr;if(n&&n<_countof(temp))_wfopen_s(&file,(std::wstring(temp)+name).c_str(),L"wb");
        if(file){
            BITMAPFILEHEADER fh{};BITMAPINFOHEADER ih{};const UINT stride=(d.Width*3+3)&~3u;
            fh.bfType=0x4d42;fh.bfOffBits=sizeof(fh)+sizeof(ih);fh.bfSize=fh.bfOffBits+stride*d.Height;
            ih.biSize=sizeof(ih);ih.biWidth=LONG(d.Width);ih.biHeight=-LONG(d.Height);ih.biPlanes=1;ih.biBitCount=24;ih.biCompression=BI_RGB;ih.biSizeImage=stride*d.Height;
            fwrite(&fh,1,sizeof(fh),file);fwrite(&ih,1,sizeof(ih),file);
            std::vector<unsigned char> row(stride);
            for(UINT y=0;y<d.Height;++y){
                const auto* src=reinterpret_cast<const uint32_t*>(static_cast<const unsigned char*>(map.pData)+size_t(y)*map.RowPitch);
                for(UINT x=0;x<d.Width;++x){uint32_t v=src[x];unsigned r,g,b;
                    if(d.Format==DXGI_FORMAT_R10G10B10A2_UNORM){r=((v&1023u)*255u+511u)/1023u;g=(((v>>10)&1023u)*255u+511u)/1023u;b=(((v>>20)&1023u)*255u+511u)/1023u;}
                    else if(d.Format==DXGI_FORMAT_B8G8R8A8_UNORM){b=v&255u;g=(v>>8)&255u;r=(v>>16)&255u;}
                    else{r=v&255u;g=(v>>8)&255u;b=(v>>16)&255u;}
                    row[3*x]=static_cast<unsigned char>(b);row[3*x+1]=static_cast<unsigned char>(g);row[3*x+2]=static_cast<unsigned char>(r);
                }fwrite(row.data(),1,row.size(),file);
            }fclose(file);Log("Saved F12 diagnostic texture %ux%u",d.Width,d.Height);
        }else Log("Could not open source screenshot file");
        ctx->Unmap(staging.Get(),0);
    }
    void SaveSource(){
        if(haveFrame)SaveTexture(frame.Get(),L"ComplexVR_Alpha3j_source.bmp");
        if(haveOutput){SaveTexture(output[0].Get(),L"ComplexVR_Alpha3j_left.bmp");SaveTexture(output[1].Get(),L"ComplexVR_Alpha3j_right.bmp");}
    }
};
bool GameHasFocus(){
    DWORD pid=0; HWND fg=GetForegroundWindow();
    if(fg)GetWindowThreadProcessId(fg,&pid);
    return pid==GetCurrentProcessId();
}
struct Hotkeys {
    bool previous[15]{};
    const int keys[15]={VK_F4,VK_F5,VK_F6,VK_F7,VK_F9,VK_F10,VK_F12,VK_F2,VK_F3,VK_PRIOR,VK_NEXT,VK_END,VK_F11,VK_F1,VK_HOME};
    void Poll(bool (&hit)[15]){
        const bool focused=GameHasFocus();
        for(unsigned i=0;i<15;++i){bool down=(GetAsyncKeyState(keys[i])&0x8000)!=0;hit[i]=focused&&down&&!previous[i];previous[i]=down;}
    }
};
// Feed relative mouse events into this game's own message pump, without
// synthesizing a system-wide WM_INPUT or touching physical mouse packets.
// Exact EXE IAT slots verified against the uploaded build. A private message
// carries no pointer; the synthetic RAWINPUT exists only on the game thread
// during its WndProc call. Failed installation falls back to SendInput.
using RawDataFn=decltype(&::GetRawInputData);
using DispatchFn=decltype(&::DispatchMessageW);
using DefWindowFn=decltype(&::DefWindowProcW);
RawDataFn g_realRaw=nullptr;
DispatchFn g_realDispatch=nullptr;
DefWindowFn g_realDefWindow=nullptr;
std::atomic<UINT> g_headMessage{0};
std::atomic<bool> g_rawEnabled{false};
std::atomic<unsigned long long> g_rawPosted{0},g_rawDispatched{0},g_rawRead{0};
SRWLOCK g_headLock=SRWLOCK_INIT;
LONG g_headX=0,g_headY=0;
bool g_headPending=false;
ULONGLONG g_headStamp=0,g_headPostedAt=0;
thread_local RAWINPUT g_headPacket{};
thread_local bool g_headPacketActive=false,g_headPacketRead=false;
HRAWINPUT HeadPacketHandle(){return reinterpret_cast<HRAWINPUT>(&g_headPacket);}
void ClearRawHead(){
    g_rawEnabled=false;
    AcquireSRWLockExclusive(&g_headLock);g_headX=g_headY=0;ReleaseSRWLockExclusive(&g_headLock);
}
UINT WINAPI HeadRawData(HRAWINPUT handle,UINT cmd,LPVOID data,PUINT size,UINT headerSize){
    if(!g_headPacketActive||handle!=HeadPacketHandle())return g_realRaw(handle,cmd,data,size,headerSize);
    if(!size||headerSize!=sizeof(RAWINPUTHEADER)||(cmd!=RID_INPUT&&cmd!=RID_HEADER)){
        SetLastError(ERROR_INVALID_PARAMETER);return UINT(-1);
    }
    UINT bytes=cmd==RID_HEADER?UINT(sizeof(RAWINPUTHEADER)):UINT(sizeof(RAWINPUT));
    if(!data){*size=bytes;return 0;}
    if(*size<bytes){*size=bytes;SetLastError(ERROR_INSUFFICIENT_BUFFER);return UINT(-1);}
    std::memcpy(data,&g_headPacket,bytes);
    if(cmd==RID_INPUT&&!g_headPacketRead){g_headPacketRead=true;++g_rawRead;}
    return bytes;
}
LRESULT WINAPI HeadDefWindow(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    if(g_headPacketActive&&msg==WM_INPUT&&lp==reinterpret_cast<LPARAM>(HeadPacketHandle()))return 0;
    return g_realDefWindow(hwnd,msg,wp,lp);
}
LRESULT WINAPI HeadDispatch(const MSG* msg){
    const UINT privateMsg=g_headMessage.load();
    if(!msg||!privateMsg||msg->message!=privateMsg||msg->wParam!=0x43565242u)return g_realDispatch(msg);
    LONG x=0,y=0;ULONGLONG stamp=0;
    AcquireSRWLockExclusive(&g_headLock);
    x=g_headX;y=g_headY;stamp=g_headPostedAt;g_headX=g_headY=0;g_headPending=false;
    ReleaseSRWLockExclusive(&g_headLock);
    if(!g_rawEnabled.load()||g_headPacketActive||!GameHasFocus()||!msg->hwnd||GetTickCount64()-stamp>100||(!x&&!y))return 0;
    DWORD pid=0;GetWindowThreadProcessId(msg->hwnd,&pid);
    if(pid!=GetCurrentProcessId())return 0;
    auto proc=reinterpret_cast<WNDPROC>(GetWindowLongPtrW(msg->hwnd,GWLP_WNDPROC));
    if(!proc)return 0;
    g_headPacket={};g_headPacket.header.dwType=RIM_TYPEMOUSE;
    g_headPacket.header.dwSize=sizeof(RAWINPUT);g_headPacket.header.wParam=RIM_INPUT;
    g_headPacket.data.mouse.usFlags=MOUSE_MOVE_RELATIVE;
    g_headPacket.data.mouse.lLastX=x;g_headPacket.data.mouse.lLastY=y;
    g_headPacketActive=true;g_headPacketRead=false;++g_rawDispatched;
    CallWindowProcW(proc,msg->hwnd,WM_INPUT,RIM_INPUT,reinterpret_cast<LPARAM>(HeadPacketHandle()));
    g_headPacketActive=false;
    return 0;
}
bool InstallRawHead(){
    if(!EnvFlag(L"COMPLEXVR_RAW_INPUT"))return false;
    if(g_headMessage.load())return true;
    auto* base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    if(!base)return false;
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<64||dos->e_lfanew>4096)return false;
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||nt->OptionalHeader.SizeOfImage!=0x0700f000)return false;
    HMODULE user=GetModuleHandleW(L"user32.dll");if(!user)return false;
    g_realRaw=reinterpret_cast<RawDataFn>(GetProcAddress(user,"GetRawInputData"));
    g_realDispatch=reinterpret_cast<DispatchFn>(GetProcAddress(user,"DispatchMessageW"));
    g_realDefWindow=reinterpret_cast<DefWindowFn>(GetProcAddress(user,"DefWindowProcW"));
    struct Slot{size_t rva;void* original;void* hook;};
    const Slot slots[]={
        {0x4d34080,reinterpret_cast<void*>(g_realRaw),reinterpret_cast<void*>(&HeadRawData)},
        {0x4d343d8,reinterpret_cast<void*>(g_realDefWindow),reinterpret_cast<void*>(&HeadDefWindow)},
        {0x4d34280,reinterpret_cast<void*>(g_realDispatch),reinterpret_cast<void*>(&HeadDispatch)}};
    for(auto& s:slots){if(!s.original||*reinterpret_cast<void**>(base+s.rva)!=s.original){Log("Raw head input refused: IAT mismatch RVA=%zx",s.rva);return false;}}
    UINT msg=RegisterWindowMessageW(L"ComplexExpeditionVR.Alpha3j.HeadInput");if(!msg)return false;
    unsigned patched=0;
    for(auto& s:slots){
        auto** slot=reinterpret_cast<void**>(base+s.rva);DWORD old=0;
        if(!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old))break;
        InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(slot),s.hook);
        DWORD ignored=0;VirtualProtect(slot,sizeof(void*),old,&ignored);++patched;
    }
    if(patched!=3){
        // Partial hooks are inert without the private message ID. Restore where possible.
        while(patched){auto& s=slots[--patched];auto** slot=reinterpret_cast<void**>(base+s.rva);DWORD old=0;
            if(VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old)){
                InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(slot),s.original);
                DWORD ignored=0;VirtualProtect(slot,sizeof(void*),old,&ignored);
            }}
        Log("Raw head input patch incomplete; using SendInput");return false;
    }
    g_headMessage=msg;Log("Game-local raw mouse path installed (three exact-build IAT slots)");return true;
}
bool QueueRawHead(LONG x,LONG y){
    HWND hwnd=GetForegroundWindow();DWORD pid=0;
    if(!hwnd||!GetWindowThreadProcessId(hwnd,&pid)||pid!=GetCurrentProcessId())return false;
    g_rawEnabled=true;
    AcquireSRWLockExclusive(&g_headLock);
    const ULONGLONG now=GetTickCount64();
    if(now-g_headStamp>100)g_headX=g_headY=0;
    if(g_headPending&&now-g_headPostedAt>150){g_headPending=false;g_headX=g_headY=0;}
    g_headX=std::clamp(g_headX+x,-250L,250L);g_headY=std::clamp(g_headY+y,-250L,250L);g_headStamp=now;
    bool ok=true;
    if(!g_headPending){
        ok=PostMessageW(hwnd,g_headMessage.load(),0x43565242u,0)!=FALSE;
        if(ok){g_headPending=true;g_headPostedAt=now;++g_rawPosted;}else{g_headX=g_headY=0;}
    }
    ReleaseSRWLockExclusive(&g_headLock);return ok;
}
struct HeadMouse {
    bool enabled=true,valid=false,raw=false;
    explicit HeadMouse(bool enableRaw){if(enableRaw)raw=InstallRawHead();}
    unsigned long long sent=0;
    const bool allowVisible=EnvFlag(L"COMPLEXVR_MOUSE_VISIBLE");
    const char* blocked=nullptr;
    double gainX=EnvNumber(L"COMPLEXVR_MOUSE_X",8.0,-100,100),gainY=EnvNumber(L"COMPLEXVR_MOUSE_Y",8.0,-100,100);
    double yaw=0,pitch=0,fracX=0,fracY=0;
    void Reset(){valid=false;fracX=fracY=0;if(raw)ClearRawHead();}
    void Block(const char* reason){if(blocked!=reason){Log("Head look paused: %s",reason);blocked=reason;}Reset();}
    void Update(const vr::TrackedDevicePose_t& p,bool live){
        CURSORINFO ci{};ci.cbSize=sizeof(ci);
        bool cursorVisible=GetCursorInfo(&ci)&&(ci.flags&CURSOR_SHOWING)!=0;
        if(!enabled||!live){Block("disabled");return;}
        if(!GameHasFocus()){Block("game not focused");return;}
        if(!p.bPoseIsValid||!p.bDeviceIsConnected){Block("invalid HMD pose");return;}
        if(cursorVisible&&!allowVisible){Block("visible cursor");return;}
        blocked=nullptr;
        const auto& m=p.mDeviceToAbsoluteTracking.m;
        // OpenVR forward is negative Z. Pitch up -> negative mouse Y.
        auto a=complexvr::FromForward(-m[0][2],-m[1][2],-m[2][2]);
        if(!std::isfinite(a.yaw)||!std::isfinite(a.pitch)||std::abs(a.pitch)>85){Reset();return;}
        if(!valid){yaw=a.yaw;pitch=a.pitch;valid=true;Log("Head mouse baseline yaw=%.2f pitch=%.2f",yaw,pitch);return;}
        // Reject tracking jumps, preserve sub-count motion and rebase on focus loss.
        auto counts=complexvr::RelativeMouse({yaw,pitch},a,gainX,gainY,fracX,fracY);yaw=a.yaw;pitch=a.pitch;
        if(!counts.valid){Reset();return;}
        LONG x=counts.x,y=counts.y;
        if(x||y){
            if(raw){if(QueueRawHead(x,y))++sent;else{static bool once=false;if(!once){once=true;Log("Head raw queue failed; try START_VR_MOUSE.cmd");}}return;}
            INPUT i{};i.type=INPUT_MOUSE;i.mi.dx=x;i.mi.dy=y;i.mi.dwFlags=MOUSEEVENTF_MOVE|MOUSEEVENTF_MOVE_NOCOALESCE;
            if(SendInput(1,&i,sizeof(i))!=1){static bool logged=false;if(!logged){logged=true;Log("Head mouse SendInput failed error=%lu",GetLastError());}}else ++sent;}
    }
};
#include "controller_input.h"
DWORD WINAPI VRThread(void*) {
    wchar_t manual[8]{};
    const bool autoStart=!(GetEnvironmentVariableW(L"COMPLEXVR_MANUAL",manual,_countof(manual))==1&&manual[0]==L'1');
    Log("VR worker started; auto=%d; F8 toggles VR in any focused game window",int(autoStart));
    bool last=(GetAsyncKeyState(VK_F8)&0x8000)!=0;
    unsigned autoAttempts=0;
    bool autoCancelled=!autoStart;
    const ULONGLONG workerStart=GetTickCount64();
    ULONGLONG nextAttempt=0,lastIdleLog=0;
    for(;;){
        bool down=(GetAsyncKeyState(VK_F8)&0x8000)!=0;
        bool automaticAttempt=false;
        if(down&&!last&&GameHasFocus()){
            autoCancelled=true; bool next=!g_requested.load();g_requested=next;Log("F8 request=%d",int(next));
        }
        last=down;
        ULONGLONG now=GetTickCount64(),first=g_firstFrameTick.load();
        if(autoStart&&!autoCancelled)MaybeProbe(workerStart);
        const bool framesReady=first&&now>=first+1500&&g_frames.load()>=3;
        const bool timeoutReady=now-workerStart>=9000;
        if(!g_requested.load()&&!autoCancelled&&autoAttempts<3&&now>=nextAttempt&&(framesReady||timeoutReady)){
            ++autoAttempts; automaticAttempt=true; g_requested=true;
            Log("Automatic VR start attempt %u/3 (trigger=%s Present=%llu)",autoAttempts,framesReady?"frames":"independent startup timer",g_frames.load());
        }
        if(!g_requested.load()){
            if(!first&&now-lastIdleLog>=5000){lastIdleLog=now;Log("Waiting for compatible D3D11 Present; no game frame detected yet");}
            Sleep(20);continue;
        }
        {
            Runtime vr;
            if(!vr.Init()){
                g_requested=false; nextAttempt=GetTickCount64()+4000;
                if(!automaticAttempt||autoAttempts>=3){autoCancelled=true;Log("VR initialization stopped; check SteamVR and press F8 to retry");}
                continue;
            }
            autoCancelled=true;
            // Drop stale frames from an earlier session; a new bridge will be made.
            {auto& s=State();std::lock_guard<std::mutex> l(s.lock);s.bridge.reset();}
            g_ready=true;
            Receiver rx;
            std::shared_ptr<Bridge> failedBridge;
            ULONGLONG lastLog=0,lastWaitLog=0;
            bool firstSubmit=true,firstSuccess=true;int lastProjectionMode=-1;
            const bool stereo=EnvFlag(L"COMPLEXVR_STEREO");
            const bool taggedPose=stereo&&!EnvFlag(L"COMPLEXVR_LEGACY_POSE");
            complexvr::PoseSubmitGate poseGate;
            unsigned long long poseSubmitted=0,poseSkipped=0,poseErrors=0;
            Log("Stereo submission=%s; pose association is best-effort at Present",taggedPose?"captured eye-pair pose, no repeated stale frame submits":"legacy compositor pose");
            // Keep source projection constant for the session (no changing
            // matrices between eyes or frames). Receiver samples a wider ray
            // span than physical lens rays to produce REAL zoom-out, rather
            // than scaling source and inverse mapping by equal factors.
            const float viewLimit=stereo?float(EnvNumber(L"COMPLEXVR_VIEW_LIMIT",complexvr::kMaxViewScale,1.,complexvr::kMaxViewScale)):1.f;
            float viewScale=stereo?complexvr::ClampViewScale(float(EnvNumber(L"COMPLEXVR_VIEW_SCALE",complexvr::kDefaultViewScale,1.,complexvr::kMaxViewScale)),viewLimit):1.f;
            g_nativeFovScale=viewLimit;
            const auto sourceCoverage=complexvr::CommonSourceCoverage(vr.frusta,viewLimit);
            const bool nativeProjection=stereo&&InstallNativeProjection(vr.frusta,sourceCoverage);
            bool viewDiscontinuity=false;
            auto logView=[&](){
                if(!stereo)return;
                Log("View scale=%.3f center-ray magnification=%.3f source reserve=%.3f; F2 zoom out, F3 zoom in, Home optical",viewScale,1.f/viewScale,viewLimit);
                for(unsigned i=0;i<2;++i){
                    const auto actual=complexvr::ProjectionFov(complexvr::NativeProjection(complexvr::ScaledViewFrustum(vr.frusta[i],viewScale)));
                    Log("Eye %u effective scene angular span H/V=%.2f/%.2f deg (not physical headset FOV)",i,actual.horizontal,actual.vertical);
                }
            };
            if(stereo)Log("Common centered source tangents X=%.5f Y=%.5f; fixed reserve and independent view scale",sourceCoverage.halfX,sourceCoverage.halfY);
            logView();
            bool confirmed=!stereo;
            const unsigned eyeW=EnvFlag(L"COMPLEXVR_HIGH")?std::clamp(vr.recommendedW,720u,2400u):1080u;
            const unsigned eyeH=EnvFlag(L"COMPLEXVR_HIGH")?std::clamp(vr.recommendedH,800u,2800u):1200u;
            const bool nativeHead=nativeProjection&&complexvr::ValidEyes(vr.eyeOffsets)&&InstallNativeView();
            HeadNative head;
            double depth=EnvFlag(L"COMPLEXVR_ZERO_DEPTH")?0.:EnvNumber(L"COMPLEXVR_DEPTH",1.,0.,1.);
            bool saveRequested=false;
            complexvr::ScaleEyePair(vr.eyeOffsets,depth,head.sample.eyes);
            head.Reset();g_viewMask=0;g_viewCalls=0;g_pairs=0;
            if(stereo&&(!nativeProjection||!nativeHead))Log("Calibrated stereo unavailable: native projection=%d native view=%d. Submission blocked. Use START_VR_MONO.cmd or send logs.",int(nativeProjection),int(nativeHead));
            Log("Independent view scale, stereo baseline scale=%.2f (F9 shared center, F10 full, PgUp/PgDn +/- .25)",depth);
            HeadMouse mouse(!nativeHead);Hotkeys hotkeys;ControllerControls controls;
            Log("Camera mode=%s; Portal Alpha7b no-extra-filter pose guard; both eyes latch one sample",nativeHead?"experimental native render view":"legacy mouse");
            Log("Head look path=%s; visible cursor allowed=%d; source FOV reserve=%.3f",nativeHead?"UE stereo render camera":(mouse.raw?"game-local raw mouse":"SendInput"),int(mouse.allowVisible),g_nativeFovScale.load());
            Log("Mode=%s eye=%ux%u; head mouse X=%.2f Y=%.2f; common projection, adjustable constant view scale",stereo?"UE native SBS requested (F6 confirm after checking game level)":"centered MONO",eyeW,eyeH,mouse.gainX,mouse.gainY);
            while(g_requested.load()){
                // Retry capture discovery even when OpenVR starts before the game renders.
                MaybeProbe(workerStart);
                // Poll stop even while there is no frame. WaitGetPoses is never on the game thread.
                bool key=(GetAsyncKeyState(VK_F8)&0x8000)!=0;
                if(key&&!last&&GameHasFocus()){g_requested=false;Log("F8 stop requested");break;}last=key;
                std::shared_ptr<Bridge> b;
                {auto& s=State();std::lock_guard<std::mutex> l(s.lock);b=s.bridge;}
                if(!b){
                    controls.Pause();
                    ULONGLONG t=GetTickCount64();if(t-lastWaitLog>=3000){lastWaitLog=t;Log("OpenVR initialized; waiting for capture bridge (Present=%llu)",g_frames.load());}
                    Sleep(10);continue;
                }
                if(rx.bridge!=b){
                    controls.Pause();
                    rx=Receiver{};if(failedBridge==b){Sleep(20);continue;}
                    if(!rx.Init(b,eyeW,eyeH)){failedBridge=b;rx=Receiver{};g_requested=false;break;}
                    failedBridge.reset();confirmed=!stereo;mouse.Reset();head.Reset();
                    if(stereo)Log("Inspect desktop or F12 screenshot, then F6 only if TWO complete views are visible; not a split mono picture");
                }
                rx.Receive();
                if(!rx.haveFrame){
                    controls.Pause();
                    ULONGLONG t=GetTickCount64();if(t-lastWaitLog>=3000){lastWaitLog=t;Log("Capture bridge exists; waiting for first shared frame (captured=%llu)",g_copies.load());}
                    Sleep(5);continue;
                }
                bool hit[15]{};hotkeys.Poll(hit);
                if(hit[13])controls.SyncStanding();
                if(hit[12]){controls.enabled=!controls.enabled;controls.Pause();Log("F11 controller input enabled=%d",int(controls.enabled));}
                if(hit[0]){controls.Pause();if(nativeHead){head.enabled=!head.enabled;head.Reset();vr.compositor->ClearLastSubmittedFrame();Log("F4 native head view enabled=%d (stereo paused while disabled)",int(head.enabled));}else{mouse.enabled=!mouse.enabled;mouse.Reset();Log("F4 head mouse enabled=%d",int(mouse.enabled));}}
                if(hit[1]){controls.Pause();controls.Calibrate();mouse.Reset();head.Reset();if(stereo)vr.compositor->ClearLastSubmittedFrame();Log("F5 recenter: native yaw reference or legacy mouse baseline");}
                if(hit[2]&&stereo){
                    const float aspect=float(b->width)/float(b->height);
                    if((b->width%2)||aspect<1.4f||aspect>2.4f||b->width<1280){Log("F6 refused: invalid SBS raster %ux%u",b->width,b->height);}
                    else{controls.Pause();confirmed=!confirmed;rx.dirty=true;mouse.Reset();head.Reset();if(!confirmed)vr.compositor->ClearLastSubmittedFrame();Log("F6 native SBS user confirmation=%d",int(confirmed));}
                }
                if(hit[3]&&stereo)Log("F7: eye order fixed to native indices 0=left, 1=right; send F12 screenshots if reversed");
                if((hit[4]||hit[5]||hit[9]||hit[10]||hit[11])&&nativeHead){
                    const double requested=hit[4]?0.:(hit[5]||hit[11])?1.:std::clamp(depth+(hit[9]?.25:-.25),0.,1.);
                    if(requested!=depth){
                        controls.Pause();depth=requested;complexvr::ScaleEyePair(vr.eyeOffsets,depth,head.sample.eyes);
                        head.Invalidate();vr.compositor->ClearLastSubmittedFrame();rx.dirty=true;
                        Log("Stereo baseline scale=%.2f; shared source=%d; waiting for fresh pair",depth,int(depth==0.));
                    }
                }
                if(hit[6])saveRequested=true;
                if(stereo&&(hit[7]||hit[8]||hit[14])){
                    const float requested=complexvr::ClampViewScale(hit[14]?1.f:viewScale+(hit[7]?.05f:-.05f),viewLimit);
                    if(std::abs(requested-viewScale)>1e-5f){
                        viewScale=requested;rx.dirty=true;viewDiscontinuity=true;logView();
                    }
                }
                if(!stereo&&(hit[7]||hit[8])){double mul=hit[8]?1.1:1.0/1.1;mouse.gainX=std::clamp(mouse.gainX*mul,-100.0,100.0);mouse.gainY=std::clamp(mouse.gainY*mul,-100.0,100.0);mouse.Reset();Log("Head mouse gain X=%.3f Y=%.3f",mouse.gainX,mouse.gainY);}
                if(!confirmed){controls.Pause();if(saveRequested){rx.SaveTexture(rx.frame.Get(),L"ComplexVR_Alpha3j_source.bmp");wchar_t temp[MAX_PATH+1]{};DWORD n=GetTempPathW(_countof(temp),temp);if(n&&n<_countof(temp)){DeleteFileW((std::wstring(temp)+L"ComplexVR_Alpha3j_left.bmp").c_str());DeleteFileW((std::wstring(temp)+L"ComplexVR_Alpha3j_right.bmp").c_str());}saveRequested=false;Log("F12 before confirmation: source only");}mouse.Reset();Sleep(10);continue;}
                if(stereo&&(!nativeProjection||!nativeHead)){controls.Pause();Sleep(20);continue;}
                if(!GameHasFocus()||!vr.system->IsInputAvailable())controls.Pause();
                vr::TrackedDevicePose_t pose[vr::k_unMaxTrackedDeviceCount]{};
                auto wait=vr.compositor->WaitGetPoses(pose,vr::k_unMaxTrackedDeviceCount,nullptr,0);
                if(!g_requested.load())break;
                vr::EVRCompositorError le=wait,re=wait;
                if(wait==vr::VRCompositorError_None){
                    const auto& hmd=pose[vr::k_unTrackedDeviceIndex_Hmd];
                    bool headOK=hmd.bPoseIsValid&&hmd.bDeviceIsConnected&&hmd.eTrackingResult==vr::TrackingResult_Running_OK;
                    if(nativeHead)headOK=head.Update(hmd);else mouse.Update(hmd,true);
                    const auto lastPresent=g_lastPresentTick.load();
                    const bool fresh=lastPresent&&GetTickCount64()-lastPresent<300;
                    controls.Poll(vr.system,head,nativeHead,headOK&&fresh&&g_requested.load()&&(!stereo||(!firstSuccess&&head.enabled&&rx.calibrated)),hmd);
                    // Do not turn a flat frame, uncalibrated pair or stale mode into stereo.
                    // This is a startup/mode gate, not proof of exact render-to-pose timing.
                    if(stereo&&(!rx.calibrated||!head.enabled||rx.viewEpoch!=g_viewEpoch.load())){
                        ULONGLONG t=GetTickCount64();if(t-lastWaitLog>=2000){lastWaitLog=t;Log("Waiting for aligned native pair: projection mask=%u view mask=%u captured epoch=%llu current epoch=%llu completed pairs=%llu",g_nativeMask.load(),g_viewMask.load(),static_cast<unsigned long long>(rx.viewEpoch),static_cast<unsigned long long>(g_viewEpoch.load()),g_pairs.load());}
                        Sleep(1);continue;
                    }
                    const bool poseUsable=!taggedPose||(headOK&&rx.poseTag.Usable(g_viewEpoch.load(),GetTickCount64()));
                    if(taggedPose&&!poseUsable){
                        ++poseSkipped;
                        const auto t=GetTickCount64();if(t-lastWaitLog>=2000){lastWaitLog=t;Log("Waiting for fresh captured render pose: pair=%llu captured epoch=%llu current epoch=%llu capture=%llu head valid=%d",static_cast<unsigned long long>(rx.poseTag.render.pair),static_cast<unsigned long long>(rx.poseTag.render.epoch),static_cast<unsigned long long>(g_viewEpoch.load()),static_cast<unsigned long long>(rx.poseTag.capture),int(headOK));}
                        // Keep SteamVR's last submitted frame; never mislabel it with a newer pose.
                        continue;
                    }
                    if(rx.dirty||saveRequested)rx.RenderEyes(vr.frusta,stereo,sourceCoverage,stereo&&depth==0.,viewScale);
                    if(saveRequested){rx.SaveSource();saveRequested=false;Log("F12 coherent source+eye texture capture, baseline=%.2f view scale=%.3f source=%ux%u output=%ux%u",depth,viewScale,b->width,b->height,eyeW,eyeH);}
                    const int mode=stereo?(depth==0.?4:2):3;
                    if(mode!=lastProjectionMode){lastProjectionMode=mode;Log("Receiver projection mode=%s native eye mask=%u; shared view-scale tangent mapping",stereo?(depth==0.?"shared centered source":"two centered source eyes"):"centered mono",g_nativeMask.load());}
                    if(!taggedPose||poseGate.New(rx.poseTag)){
                        if(taggedPose){
                            // The native view latch stored the same physical pose for both eyes.
                            // Preserve that pose when a captured frame reaches the compositor later.
                            vr::VRTextureWithPose_t eyes[2]{};
                            for(unsigned i=0;i<2;++i){
                                eyes[i].handle=rx.output[i].Get();eyes[i].eType=vr::TextureType_DirectX;eyes[i].eColorSpace=vr::ColorSpace_Gamma;
                                std::memcpy(eyes[i].mDeviceToAbsoluteTracking.m,rx.poseTag.render.pose.tracking,sizeof(eyes[i].mDeviceToAbsoluteTracking.m));
                            }
                            const auto flags=static_cast<vr::EVRSubmitFlags>(vr::Submit_TextureWithPose|((poseGate.Discontinuity(rx.poseTag)||viewDiscontinuity)?vr::Submit_FrameDiscontinuity:vr::Submit_Default));
                            le=vr.compositor->Submit(vr::Eye_Left,&eyes[0],nullptr,flags);
                            re=vr.compositor->Submit(vr::Eye_Right,&eyes[1],nullptr,flags);
                            // Consume once even on error; do not continually resubmit a bad pair.
                            poseGate.Mark(rx.poseTag);
                            if(le==vr::VRCompositorError_None&&re==vr::VRCompositorError_None){++poseSubmitted;viewDiscontinuity=false;}
                            else{++poseErrors;if(poseErrors<=3||poseErrors%120==0)Log("Pose-tagged Submit rejected L=%d R=%d; try START_VR_LEGACY_POSE.cmd if persistent",int(le),int(re));}
                        }else{
                            vr::Texture_t left{rx.output[0].Get(),vr::TextureType_DirectX,vr::ColorSpace_Gamma};
                            vr::Texture_t right{rx.output[1].Get(),vr::TextureType_DirectX,vr::ColorSpace_Gamma};
                            le=vr.compositor->Submit(vr::Eye_Left,&left);
                            re=vr.compositor->Submit(vr::Eye_Right,&right);
                        }
                        if(firstSubmit){Log("First %s Submit L=%d R=%d",stereo?"SBS":"CENTERED MONO",int(le),int(re));firstSubmit=false;}
                        if(le==vr::VRCompositorError_None&&re==vr::VRCompositorError_None){
                            if(firstSuccess){Log("First successful %s Submit L=0 R=0",stereo?"SBS":"CENTERED MONO");firstSuccess=false;}
                            vr.compositor->PostPresentHandoff();
                        }
                    }else{++poseSkipped;/* compositor reuses its last submitted texture and pose */}
                }else{controls.Pause();mouse.Reset();Sleep(15);}
                ULONGLONG now=GetTickCount64();
                if(now-lastLog>=2000){lastLog=now;auto& p=pose[vr::k_unTrackedDeviceIndex_Hmd];
                    if(taggedPose){
                        const auto& t=rx.poseTag;const auto current=complexvr::StampPose(p.mDeviceToAbsoluteTracking.m,now);
                        Log("Render pose: capture=%llu pair=%llu sample=%llu pose-age=%llu ms capture-age=%llu ms angle-to-latest=%.2f deg submitted=%llu skipped=%llu errors=%llu",static_cast<unsigned long long>(t.capture),static_cast<unsigned long long>(t.render.pair),static_cast<unsigned long long>(t.render.sequence),static_cast<unsigned long long>(t.render.pose.valid&&now>=t.render.pose.sampledAt?now-t.render.pose.sampledAt:0),static_cast<unsigned long long>(now>=t.capturedAt?now-t.capturedAt:0),complexvr::PoseAngleDifference(t.render.pose,current),poseSubmitted,poseSkipped,poseErrors);
                    }
                    if(stereo)Log("Projection diagnostic: source reserve=%.3f view scale=%.3f magnification=%.3f native active=%d eye mask=%u calls L=%u R=%u rejected=%u source=%ux%u receiver mode=%d",g_nativeFovScale.load(),viewScale,1.f/viewScale,int(g_nativeActive.load()),g_nativeMask.load(),g_projectionCalls[0].load(),g_projectionCalls[1].load(),g_projectionRejected.load(),b->width,b->height,lastProjectionMode);
                    if(!nativeHead&&mouse.raw&&mouse.sent>30&&g_rawRead.load()==0)Log("Raw head events not read by game yet; try START_VR_MOUSE.cmd if view stays still");
                    if(nativeHead){Log("Native head enabled=%d accepted=%llu rejected=%llu view calls=%llu eye mask=%u; no extra prediction or smoothing",int(head.enabled),head.accepted,head.rejected,g_viewCalls.load(),g_viewMask.load());if(head.accepted>180&&g_viewMask.load()!=3)Log("Native stereo view not observed for both eyes; stop and collect logs, or try START_VR_MONO.cmd");}
                    else Log("Head look path=%s events=%llu raw posted=%llu dispatched=%llu read=%llu yaw=%.2f pitch=%.2f enabled=%d focus=%d",mouse.raw?"raw":"SendInput",mouse.sent,g_rawPosted.load(),g_rawDispatched.load(),g_rawRead.load(),mouse.yaw,mouse.pitch,int(mouse.enabled),int(GameHasFocus()));
                    Log("Present=%llu captured=%llu skipped=%llu wait=%d L=%d R=%d HMDvalid=%d pos=(%.3f,%.3f,%.3f) rotrow0=(%.3f,%.3f,%.3f)",
                        g_frames.load(),g_copies.load(),g_skips.load(),int(wait),int(le),int(re),int(p.bPoseIsValid),
                        p.mDeviceToAbsoluteTracking.m[0][3],p.mDeviceToAbsoluteTracking.m[1][3],p.mDeviceToAbsoluteTracking.m[2][3],
                        p.mDeviceToAbsoluteTracking.m[0][0],p.mDeviceToAbsoluteTracking.m[0][1],p.mDeviceToAbsoluteTracking.m[0][2]);
                }
            }
            controls.Pause();mouse.Reset();head.Reset();g_nativeActive=false;g_ready=false;
            {auto& s=State();std::lock_guard<std::mutex> l(s.lock);s.bridge.reset();}
            vr.compositor->ClearLastSubmittedFrame();
            // Release the receiver before shutting down OpenVR.
            Log("VR session stopped");
        }
        Sleep(20);
    }
}
void EnsureWorker(){
    bool expected=false;
    if(g_started.compare_exchange_strong(expected,true)){
        HANDLE t=CreateThread(nullptr,0,VRThread,nullptr,0,nullptr);
        if(t)CloseHandle(t);else{g_started=false;Log("Worker creation failed error=%lu",GetLastError());}
    }
}

// Render thread: no OpenVR calls, no blocking mutex acquisition, no CPU readback.
void Capture(IDXGISwapChain* sc,UINT flags){
    if(flags&DXGI_PRESENT_TEST)return;
    DXGI_SWAP_CHAIN_DESC desc{};
    HRESULT descHr=sc->GetDesc(&desc);
    if(!g_loggedPresent.exchange(true))Log("First Present hook reached; GetDesc=%08lx HWND=%p reported=%ux%u format=%u",descHr,desc.OutputWindow,desc.BufferDesc.Width,desc.BufferDesc.Height,unsigned(desc.BufferDesc.Format));
    if(FAILED(descHr)||!desc.OutputWindow||!IsWindowVisible(desc.OutputWindow))return;
    RECT client{};DWORD owner=0;GetWindowThreadProcessId(desc.OutputWindow,&owner);
    if(owner!=GetCurrentProcessId()||!GetClientRect(desc.OutputWindow,&client)||client.right-client.left<320||client.bottom-client.top<200)return;
    ComPtr<ID3D11Device> dev;
    if(FAILED(sc->GetDevice(IID_PPV_ARGS(dev.GetAddressOf())))){
        if(!g_loggedD3D12.exchange(true))Log("Swap chain not D3D11; use -dx11 -nohmd and restart");return;
    }
    HWND previous=g_window.load();
    if(previous!=desc.OutputWindow){
        RECT old{};bool oldValid=previous&&IsWindow(previous)&&IsWindowVisible(previous)&&GetClientRect(previous,&old);
        long long area=1LL*(client.right-client.left)*(client.bottom-client.top);
        long long oldArea=oldValid?1LL*(old.right-old.left)*(old.bottom-old.top):0;
        if(!oldValid||GetForegroundWindow()==desc.OutputWindow||area>oldArea){
            g_window=desc.OutputWindow;Log("D3D11 game swap chain detected HWND=%p client=%ldx%ld; automatic startup armed",desc.OutputWindow,client.right-client.left,client.bottom-client.top);
        }
    }
    if(g_window.load()!=desc.OutputWindow)return;
    g_lastPresentTick=GetTickCount64();
    if(++g_frames==1)g_firstFrameTick=g_lastPresentTick.load();
    EnsureWorker();
    if(!g_ready.load()||!g_requested.load())return;
    // Limit capture cost; 60 Hz default, adjustable up to 90. Drop busy frames instead of waiting.
    static std::atomic<ULONGLONG> lastCapture{0};
    ULONGLONG now=GetTickCount64(),prev=lastCapture.load();
    static const auto interval=static_cast<ULONGLONG>(std::ceil(1000.0/EnvNumber(L"COMPLEXVR_CAPTURE_FPS",60,30,90)));
    if(now-prev<interval||!lastCapture.compare_exchange_strong(prev,now))return;
    auto& s=State();
    std::unique_lock<std::mutex> l(s.lock,std::try_to_lock);
    if(!l.owns_lock()){++g_skips;return;}
    ComPtr<ID3D11Texture2D> back;
    HRESULT hr=sc->GetBuffer(0,IID_PPV_ARGS(back.GetAddressOf()));
    if(FAILED(hr)){++g_skips;static std::atomic<bool> logged{false};if(!logged.exchange(true))Log("GetBuffer failed hr=%08lx",hr);return;}
    D3D11_TEXTURE2D_DESC bd{};back->GetDesc(&bd);auto fmt=TypedFormat(bd.Format);
    if(fmt==DXGI_FORMAT_UNKNOWN||bd.SampleDesc.Count!=1||bd.ArraySize!=1||bd.MipLevels!=1){
        Log("Unsupported backbuffer layout: format=%u samples=%u array=%u mips=%u. Supported: 8-bit RGBA/BGRA or 10-bit R10G10B10A2, single sample/mip/array.",unsigned(bd.Format),bd.SampleDesc.Count,bd.ArraySize,bd.MipLevels);
        g_requested=false;return;
    }
    auto b=s.bridge;
    if(!b||b->sourceDevice.Get()!=dev.Get()||b->width!=bd.Width||b->height!=bd.Height||b->format!=fmt){
        b=MakeBridge(dev.Get(),bd,fmt);if(!b){g_requested=false;return;}s.bridge=b;
    }
    hr=b->mutex->AcquireSync(0,0);
    if(hr!=S_OK){++g_skips;if(hr==WAIT_ABANDONED){Log("Capture keyed mutex abandoned");g_requested=false;}return;}
    // Best-effort correspondence: latest completed stereo view pair at Present.
    // No exact UE render-frame identifier is available in this hook.
    const auto rendered=ReadCompletedPose();
    const auto captureTick=GetTickCount64();
    const auto captureId=g_copies.load()+1;
    ComPtr<ID3D11DeviceContext> ctx;dev->GetImmediateContext(ctx.GetAddressOf());
    ctx->CopyResource(b->shared.Get(),back.Get());ctx->Flush();
    {std::lock_guard<std::mutex> tagLock(b->poseLock);b->poseTag={rendered,captureId,captureTick};}
    b->calibrated.store(g_nativeActive.load()&&g_nativeMask.load()==3&&g_projectionLoggedGeneration[0].load()==g_projectionGeneration.load()&&g_projectionLoggedGeneration[1].load()==g_projectionGeneration.load());
    const auto epoch=g_viewEpoch.load();
    b->viewEpoch.store(g_completedViewEpoch.load()==epoch?epoch:0);
    hr=b->mutex->ReleaseSync(1);
    if(FAILED(hr)){Log("Capture ReleaseSync failed hr=%08lx",hr);g_requested=false;return;}
    ++g_copies;
}
thread_local bool g_inPresent=false;
using PresentFn=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*,UINT,UINT);
using Present1Fn=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*,UINT,UINT,const DXGI_PRESENT_PARAMETERS*);
HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* sc,UINT sync,UINT flags){
    auto f=Original<PresentFn>(sc,8);if(!f)return E_FAIL;
    if(g_inPresent)return f(sc,sync,flags);
    g_inPresent=true;try{Capture(sc,flags);}catch(...){g_requested=false;Log("Capture exception; VR disabled");}
    HRESULT hr=f(sc,sync,flags);g_inPresent=false;return hr;
}
HRESULT STDMETHODCALLTYPE HookPresent1(IDXGISwapChain1* sc,UINT sync,UINT flags,const DXGI_PRESENT_PARAMETERS* pp){
    auto f=Original<Present1Fn>(sc,22);if(!f)return E_FAIL;
    if(g_inPresent)return f(sc,sync,flags,pp);
    g_inPresent=true;try{Capture(sc,flags);}catch(...){g_requested=false;Log("Capture exception; VR disabled");}
    HRESULT hr=f(sc,sync,flags,pp);g_inPresent=false;return hr;
}
void InstallSwapChain(IDXGISwapChain* sc){
    if(!sc)return;
    Log("Swap chain created object=%p",sc);
    Patch(sc,8,reinterpret_cast<void*>(&HookPresent));
    ComPtr<IDXGISwapChain1> s1;
    if(SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(s1.GetAddressOf())))){
        Patch(s1.Get(),8,reinterpret_cast<void*>(&HookPresent));
        Patch(s1.Get(),22,reinterpret_cast<void*>(&HookPresent1));
    }
    // Unreal can retain a derived DXGI interface with a different vtable.
    auto patchDerived=[&](auto* iface){Patch(iface,8,reinterpret_cast<void*>(&HookPresent));Patch(iface,22,reinterpret_cast<void*>(&HookPresent1));};
    ComPtr<IDXGISwapChain2> s2; if(SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(s2.GetAddressOf()))))patchDerived(s2.Get());
    ComPtr<IDXGISwapChain3> s3; if(SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(s3.GetAddressOf()))))patchDerived(s3.Get());
    ComPtr<IDXGISwapChain4> s4; if(SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(s4.GetAddressOf()))))patchDerived(s4.Get());
}
using CreateFn=HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*,IUnknown*,DXGI_SWAP_CHAIN_DESC*,IDXGISwapChain**);
using CreateHwndFn=HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory2*,IUnknown*,HWND,const DXGI_SWAP_CHAIN_DESC1*,const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*,IDXGIOutput*,IDXGISwapChain1**);
HRESULT STDMETHODCALLTYPE HookCreate(IDXGIFactory* factory,IUnknown* device,DXGI_SWAP_CHAIN_DESC* desc,IDXGISwapChain** out){
    auto f=Original<CreateFn>(factory,10);if(!f)return E_FAIL;
    HRESULT hr=f(factory,device,desc,out);Log("CreateSwapChain hr=%08lx",hr);if(SUCCEEDED(hr)&&out&&*out)InstallSwapChain(*out);return hr;
}
HRESULT STDMETHODCALLTYPE HookCreateHwnd(IDXGIFactory2* factory,IUnknown* device,HWND hwnd,const DXGI_SWAP_CHAIN_DESC1* desc,const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* full,IDXGIOutput* restrictOutput,IDXGISwapChain1** out){
    auto f=Original<CreateHwndFn>(factory,15);if(!f)return E_FAIL;
    HRESULT hr=f(factory,device,hwnd,desc,full,restrictOutput,out);Log("CreateSwapChainForHwnd hr=%08lx",hr);if(SUCCEEDED(hr)&&out&&*out)InstallSwapChain(*out);return hr;
}
void InstallFactory(void* object){
    if(!object)return;
    auto unknown=reinterpret_cast<IUnknown*>(object);
    ComPtr<IDXGIFactory> f;
    if(SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(f.GetAddressOf()))))Patch(f.Get(),10,reinterpret_cast<void*>(&HookCreate));
    ComPtr<IDXGIFactory1> f1;
    if(SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(f1.GetAddressOf()))))Patch(f1.Get(),10,reinterpret_cast<void*>(&HookCreate));
    ComPtr<IDXGIFactory2> f2;
    if(SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(f2.GetAddressOf())))){
        Patch(f2.Get(),10,reinterpret_cast<void*>(&HookCreate));Patch(f2.Get(),15,reinterpret_cast<void*>(&HookCreateHwnd));
    }
    auto patchDerived=[&](auto* iface){Patch(iface,10,reinterpret_cast<void*>(&HookCreate));Patch(iface,15,reinterpret_cast<void*>(&HookCreateHwnd));};
    ComPtr<IDXGIFactory3> f3; if(SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(f3.GetAddressOf()))))patchDerived(f3.Get());
    ComPtr<IDXGIFactory4> f4; if(SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(f4.GetAddressOf()))))patchDerived(f4.Get());
    ComPtr<IDXGIFactory5> f5; if(SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(f5.GetAddressOf()))))patchDerived(f5.Get());
    ComPtr<IDXGIFactory6> f6; if(SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(f6.GetAddressOf()))))patchDerived(f6.Get());
    ComPtr<IDXGIFactory7> f7; if(SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(f7.GetAddressOf()))))patchDerived(f7.Get());
    EnsureWorker();
}

// A game can create its swap chain through system DXGI without calling the local
// proxy's CreateDXGIFactory exports. Discover shared COM vtables using a private
// hidden D3D11 window. This is a best-effort fallback, never a game frame source.
DWORD WINAPI ProbeThread(void*) {
    if(g_frames.load())return 0;
    Log("Fallback probe: discovering system DXGI factory and D3D11 swap-chain vtables");
    using FactoryFn=HRESULT(WINAPI*)(REFIID,void**);
    auto factory=Real<FactoryFn>("CreateDXGIFactory1");
    ComPtr<IDXGIFactory1> f;
    HRESULT hr=factory?factory(IID_PPV_ARGS(f.GetAddressOf())):E_FAIL;
    Log("Fallback system factory hr=%08lx",hr);
    if(SUCCEEDED(hr)&&f)InstallFactory(f.Get());
    if(g_frames.load())return 0;
    auto d3d=GetModuleHandleW(L"d3d11.dll");
    auto create=d3d?reinterpret_cast<decltype(&D3D11CreateDeviceAndSwapChain)>(GetProcAddress(d3d,"D3D11CreateDeviceAndSwapChain")):nullptr;
    if(!create){Log("Fallback probe: D3D11CreateDeviceAndSwapChain unavailable");return 0;}
    HWND window=CreateWindowExW(0,L"STATIC",L"ComplexVR capture probe",WS_POPUP,0,0,64,64,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window){Log("Fallback probe: hidden window creation failed error=%lu",GetLastError());return 0;}
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferDesc.Width=64;desc.BufferDesc.Height=64;desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count=1;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=2;
    desc.OutputWindow=window;desc.Windowed=TRUE;desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
    {
        ComPtr<IDXGISwapChain> swap;
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        hr=create(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&desc,swap.GetAddressOf(),device.GetAddressOf(),nullptr,context.GetAddressOf());
        Log("Fallback D3D11 flip-discard probe hr=%08lx",hr);
        if(FAILED(hr)){
            swap.Reset();device.Reset();context.Reset();desc.BufferCount=1;desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
            hr=create(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&desc,swap.GetAddressOf(),device.GetAddressOf(),nullptr,context.GetAddressOf());
            Log("Fallback D3D11 legacy probe hr=%08lx",hr);
        }
        if(SUCCEEDED(hr)&&swap){InstallSwapChain(swap.Get());Log("Fallback swap-chain vtables patched; waiting for actual game Present (not guaranteed to share these vtables)");}
    }
    DestroyWindow(window);
    return 0;
}
void MaybeProbe(ULONGLONG workerStart){
    if(g_frames.load()||GetTickCount64()-workerStart<6000||!GetModuleHandleW(L"d3d11.dll"))return;
    wchar_t disabled[8]{};
    if(GetEnvironmentVariableW(L"COMPLEXVR_NO_PROBE",disabled,_countof(disabled))==1&&disabled[0]==L'1')return;
    static std::atomic<bool> launched{false};
    bool expected=false;
    if(!launched.compare_exchange_strong(expected,true))return;
    HANDLE t=CreateThread(nullptr,0,ProbeThread,nullptr,0,nullptr);
    if(t)CloseHandle(t);else{Log("Fallback probe thread creation failed error=%lu",GetLastError());}
}
}

extern "C" HRESULT WINAPI ProxyCreateDXGIFactory(REFIID riid,void** out){
    using Fn=HRESULT(WINAPI*)(REFIID,void**);auto f=Real<Fn>("CreateDXGIFactory");if(!f)return E_FAIL;
    HRESULT hr=f(riid,out);Log("DXGI factory created hr=%08lx",hr);if(SUCCEEDED(hr)&&out)InstallFactory(*out);return hr;
}
extern "C" HRESULT WINAPI ProxyCreateDXGIFactory1(REFIID riid,void** out){
    using Fn=HRESULT(WINAPI*)(REFIID,void**);auto f=Real<Fn>("CreateDXGIFactory1");if(!f)return E_FAIL;
    HRESULT hr=f(riid,out);Log("DXGI factory created hr=%08lx",hr);if(SUCCEEDED(hr)&&out)InstallFactory(*out);return hr;
}
extern "C" HRESULT WINAPI ProxyCreateDXGIFactory2(UINT flags,REFIID riid,void** out){
    using Fn=HRESULT(WINAPI*)(UINT,REFIID,void**);auto f=Real<Fn>("CreateDXGIFactory2");if(!f)return E_NOTIMPL;
    HRESULT hr=f(flags,riid,out);Log("DXGI factory2 created hr=%08lx",hr);if(SUCCEEDED(hr)&&out)InstallFactory(*out);return hr;
}
extern "C" HRESULT WINAPI ProxyDXGIGetDebugInterface1(UINT flags,REFIID riid,void** out){
    using Fn=HRESULT(WINAPI*)(UINT,REFIID,void**);auto f=Real<Fn>("DXGIGetDebugInterface1");return f?f(flags,riid,out):E_NOTIMPL;
}
extern "C" HRESULT WINAPI ProxyDXGIDeclareAdapterRemovalSupport(){
    using Fn=HRESULT(WINAPI*)();auto f=Real<Fn>("DXGIDeclareAdapterRemovalSupport");return f?f():E_NOTIMPL;
}
extern "C" ULONG_PTR WINAPI ProxyMissingExport(){return static_cast<ULONG_PTR>(E_NOTIMPL);}
extern "C" void* ProxyResolve(const char* name){
    auto f=Real<FARPROC>(name);
    if(!f){Log("Unavailable system DXGI export: %s",name);return reinterpret_cast<void*>(&ProxyMissingExport);}
    return reinterpret_cast<void*>(f);
}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID){
    if(reason==DLL_PROCESS_ATTACH)g_self=module; // No runtime init or hooks under loader lock.
    return TRUE;
}
