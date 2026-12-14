#pragma once
#include <algorithm>
#include <cmath>
namespace complexvr {
constexpr double pi=3.14159265358979323846;
struct Frustum { float left,right,top,bottom; };
struct UV { float sx,sy,bx,by,loX,loY,hiX,hiY; };
inline bool Valid(const Frustum& f){
    return std::isfinite(f.left)&&std::isfinite(f.right)&&std::isfinite(f.top)&&std::isfinite(f.bottom)
        &&f.left<0&&f.right>0&&f.top<0&&f.bottom>0
        &&f.left>-10&&f.right<10&&f.top>-10&&f.bottom<10;
}
// Portal RTX Alpha7b's symmetric full-coverage tangent rectangle, then
// fit it into the real Unreal source-eye raster aspect. Raw top/bottom are
// image-down in this renderer; keep the existing D3D11 UV convention.
struct Coverage { float halfX,halfY; };
inline Coverage FullCoverage(const Frustum (&f)[2],float aspect,float center=0.f,float zoom=1.f){
    const float mx=std::max({-f[0].left,f[0].right,-f[1].left,f[1].right});
    const float my=std::max({-f[0].top,f[0].bottom,-f[1].top,f[1].bottom});
    const float x=std::max(mx/(1.f-2.f*std::abs(center)),my*aspect)*std::max(zoom,1.f);
    return {x,x/aspect};
}
inline UV EyeUV(const Frustum (&f)[2],unsigned eye,unsigned sourceEye,bool sbs,
                unsigned width,unsigned height,float shift,float zoom){
    // Reproject rays from each runtime eye frustum into a common centered
    // pinhole raster. Do not use equal UV rectangles for asymmetric lenses.
    // In SBS mode, shift is an adjustable source optical center in eye UV.
    const float part=sbs?0.5f:1.f;
    const float origin=sbs?float(sourceEye)*part:0.f;
    const float aspect=(float(width)*part)/float(height);
    const float center=sbs?std::clamp(shift,-0.18f,0.18f):0.f;
    const auto coverage=FullCoverage(f,aspect,center,zoom);
    const float x=coverage.halfX,y=coverage.halfY;
    const auto& p=f[eye];
    const float cx=0.5f+(sbs?(sourceEye==0?center:-center):0.f);
    return {part*(p.right-p.left)/(2.f*x),(p.bottom-p.top)/(2.f*y),
        origin+part*(cx+p.left/(2.f*x)),0.5f+p.top/(2.f*y),
        origin+0.5f/float(width),0.5f/float(height),
        origin+part-0.5f/float(width),1.f-0.5f/float(height)};
}
constexpr double kDefaultFovScale=1.0;
constexpr double kMaxFovScale=1.25;
constexpr double kFovStep=0.025;
inline double ClampFovScale(double s){return std::isfinite(s)?std::clamp(s,1.0,kMaxFovScale):1.0;}
struct Projection { double sx,sy,cx,cy; };
struct AngularFov { double horizontal,vertical; };
inline AngularFov ProjectionFov(const Projection& p){
    // Recover the actual angular span in degrees from the UE row-vector
    // perspective coefficients, including each eye's asymmetric center.
    if(!std::isfinite(p.sx)||!std::isfinite(p.sy)||!std::isfinite(p.cx)||!std::isfinite(p.cy)||p.sx<=0||p.sy<=0)return {};
    return {(std::atan((1.0-p.cx)/p.sx)-std::atan((-1.0-p.cx)/p.sx))*180.0/pi,
            (std::atan((1.0-p.cy)/p.sy)-std::atan((-1.0-p.cy)/p.sy))*180.0/pi};
}
inline Projection NativeProjection(const Frustum& f,double fovScale=1.0){
    // UE row-vector, +Z forward in projection space, +Y up.
    // Runtime raw top/bottom tangents use image-space downward sign.
    fovScale=ClampFovScale(fovScale);
    return {2.0/(f.right-f.left)/fovScale,2.0/(f.bottom-f.top)/fovScale,
        -double(f.right+f.left)/(f.right-f.left),double(f.bottom+f.top)/(f.bottom-f.top)};
}
// Both Unreal source eyes use this SAME centered pinhole. Keep source aspect
// fixed to the requested SBS raster (2160x1200 or 2880x1600). The receiver
// uses these exact tangent extents even if the game clamps the raster size.
// Render a fixed wider source frustum; receiver selects the apparent view
// independently. Widening both source and sampling identically cancels zoom.
constexpr float kMaxViewScale=1.35f;
constexpr float kDefaultViewScale=1.20f;
inline float ClampViewScale(float value,float limit=kMaxViewScale){
    limit=std::isfinite(limit)?std::clamp(limit,1.f,kMaxViewScale):kMaxViewScale;
    return std::isfinite(value)?std::clamp(value,1.f,limit):1.f;
}
inline Frustum ScaledViewFrustum(const Frustum& f,float scale){
    scale=ClampViewScale(scale);
    return {f.left*scale,f.right*scale,f.top*scale,f.bottom*scale};
}
inline Coverage CommonSourceCoverage(const Frustum (&f)[2],float limit=1.f){
    const auto c=FullCoverage(f,.9f,0.f,1.02f);
    const float scale=ClampViewScale(limit);
    return {c.halfX*scale,c.halfY*scale};
}
inline Projection CommonSourceProjection(Coverage c){
    return {1.0/c.halfX,1.0/c.halfY,0.,0.};
}
// Reproject each physical optical ray into the centered source-eye raster.
// Independent lens centers belong here, not in the UE camera or a fixed shift.
inline UV CommonSourceEyeUV(const Frustum& optical,Coverage c,unsigned sourceEye,
                            unsigned width,unsigned height,float viewScale=1.f){
    // Scale tangents about the common forward ray, NOT each texture center.
    // Caller reserves coverage >= viewScale, and uses the same scale for both eyes.
    const auto f=ScaledViewFrustum(optical,viewScale);
    const float origin=.5f*float(sourceEye);
    return {.5f*(f.right-f.left)/(2.f*c.halfX),
        (f.bottom-f.top)/(2.f*c.halfY),
        origin+.5f*(.5f+f.left/(2.f*c.halfX)),
        .5f+f.top/(2.f*c.halfY),
        origin+.5f/float(width),.5f/float(height),
        origin+.5f-.5f/float(width),1.f-.5f/float(height)};
}
inline UV DirectSbsUV(unsigned sourceEye,unsigned width,unsigned height,float shift,float zoom){
    float origin=0.5f*float(sourceEye), k=1.f/std::max(zoom,1.f);
    float center=0.5f+(sourceEye==0?shift:-shift);
    return {0.5f*k,k,origin+0.5f*(center-0.5f*k),0.5f-0.5f*k,
        origin+0.5f/float(width),0.5f/float(height),origin+0.5f-0.5f/float(width),1.f-0.5f/float(height)};
}
// Native projection already describes the runtime lens frustum. Do not
// apply an additional zoom/crop to that full eye raster. Center shift is
// retained as an explicit diagnostic adjustment only.
inline UV NativeSbsUV(unsigned sourceEye,unsigned width,unsigned height,float shift=0.f){
    return DirectSbsUV(sourceEye,width,height,shift,1.f);
}
inline double WrapDegrees(double a){return std::remainder(a,360.0);}
struct Angles { double yaw,pitch; };
struct MouseCounts { long x=0,y=0; bool valid=false; };
inline MouseCounts RelativeMouse(Angles before,Angles after,double gainX,double gainY,double& fracX,double& fracY){
    const double dx=WrapDegrees(after.yaw-before.yaw),dy=after.pitch-before.pitch;
    if(!std::isfinite(dx)||!std::isfinite(dy)||std::abs(dx)>35||std::abs(dy)>35){fracX=fracY=0;return {};}
    fracX+=dx*gainX;fracY-=dy*gainY;
    long x=static_cast<long>(std::trunc(fracX)),y=static_cast<long>(std::trunc(fracY));
    fracX-=x;fracY-=y;return {x,y,true};
}
inline Angles FromForward(double x,double y,double z){
    return {std::atan2(x,-z)*180.0/pi,std::asin(std::clamp(y,-1.0,1.0))*180.0/pi};
}
}
