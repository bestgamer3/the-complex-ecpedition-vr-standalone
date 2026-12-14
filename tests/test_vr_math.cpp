#include "../src/vr_math.h"
#include <cassert>
#include <cstdio>
using namespace complexvr;
static bool near(double a,double b){return std::abs(a-b)<1e-5;}
int main(){
    Frustum f[2]={{-1.2f,.85f,-1.15f,1.02f},{-.85f,1.2f,-1.15f,1.02f}};
    assert(Valid(f[0])&&Valid(f[1]));
    auto cov=FullCoverage(f,.9f);assert(cov.halfX>=1.2f&&cov.halfY>=1.15f&&near(cov.halfX/cov.halfY,.9f));
    for(bool stereo:{false,true})for(bool swap:{false,true})for(float shift:{-.18f,0.f,.18f})for(float zoom:{1.f,1.5f}){
        unsigned w=stereo?2160:1920,h=stereo?1200:1080;
        for(unsigned i=0;i<2;++i){unsigned source=swap?1-i:i;auto u=EyeUV(f,i,source,stereo,w,h,shift,zoom);
            float rayX=-f[i].left/(f[i].right-f[i].left),rayY=-f[i].top/(f[i].bottom-f[i].top);
            double desired=stereo?0.5*source+0.5*(0.5+(source==0?shift:-shift)):0.5;
            assert(near(u.bx+rayX*u.sx,desired));assert(near(u.by+rayY*u.sy,0.5));
            assert(u.sx>0&&u.sy>0);assert(u.bx>=u.loX-0.001f&&u.bx+u.sx<=u.hiX+0.001f);
            assert(u.by>=u.loY-0.001f&&u.by+u.sy<=u.hiY+0.001f);
        }
    }
    for(auto eye:f){auto p=NativeProjection(eye);
        assert(near(p.sx*eye.left+p.cx,-1));assert(near(p.sx*eye.right+p.cx,1));
        assert(near(p.sy*(-eye.top)+p.cy,1));assert(near(p.sy*(-eye.bottom)+p.cy,-1));
    }
    for(auto eye:f){
        auto neutral=NativeProjection(eye), wide=NativeProjection(eye,1.06);
        assert(near(wide.sx*1.06,neutral.sx)&&near(wide.sy*1.06,neutral.sy));
        assert(near(wide.cx,neutral.cx)&&near(wide.cy,neutral.cy));
        const auto comfort=NativeProjection(eye,1.12),wider=NativeProjection(eye,1.20);
        auto h0=ProjectionFov(neutral),h1=ProjectionFov(comfort),h2=ProjectionFov(wider);
        assert(h2.horizontal>h1.horizontal&&h1.horizontal>h0.horizontal);
        assert(h2.vertical>h1.vertical&&h1.vertical>h0.vertical);
        assert(near(comfort.sx*1.12,neutral.sx));
        assert(near(comfort.cx,neutral.cx)&&near(comfort.cy,neutral.cy));
        assert(near(h0.horizontal,(std::atan(eye.right)-std::atan(eye.left))*180/pi));
        assert(near(h0.vertical,(std::atan(eye.bottom)-std::atan(eye.top))*180/pi));
        assert(near(NativeProjection(eye,0.8).sx,neutral.sx));
        assert(near(NativeProjection(eye,5).sx*kMaxFovScale,neutral.sx));
    }
    assert(near(kDefaultFovScale,1.0));
    // Physically identical rays from a single optical center may land at
    // different UV coordinates. Both must decode back to the same ray.
    for(double tx:{-.6,0.,.6})for(double ty:{-.5,0.,.5}){
        for(unsigned i=0;i<2;++i){
            auto pr=NativeProjection(f[i]);auto uv=NativeSbsUV(i,2160,1200);
            double x=(pr.sx*tx+pr.cx+1)*.5,y=(1-(pr.sy*ty+pr.cy))*.5;
            double srcX=uv.bx+uv.sx*x,srcY=uv.by+uv.sy*y;
            assert(near(srcX,0.5*i+0.5*x)&&near(srcY,y));
            assert(near((2*x-1-pr.cx)/pr.sx,tx));assert(near((1-2*y-pr.cy)/pr.sy,ty));
        }
    }
    assert(near(ClampFovScale(0.5),1.0));assert(near(ClampFovScale(1.7),kMaxFovScale));
    for(unsigned i=0;i<2;++i){auto u=NativeSbsUV(i,2160,1200);assert(near(u.sx,.5)&&near(u.sy,1)&&near(u.bx,i*.5)&&near(u.by,0));}
    // Common source projection: identical camera intrinsics, ray-exact
    // conversion to asymmetric HMD lenses. Independent of source raster size.
    Frustum unequal[2]={{-1.37f,.91f,-1.17f,1.06f},{-.89f,1.31f,-1.11f,1.12f}};
    auto common=CommonSourceCoverage(unequal);
    auto proj=CommonSourceProjection(common);
    assert(near(proj.cx,0)&&near(proj.cy,0));
    for(unsigned w:{1920u,2160u,2880u}){
        unsigned h=w==1920?1080:w==2160?1200:1600;
        for(bool zero:{false,true})for(unsigned i=0;i<2;++i){
            unsigned src=zero?0:i;
            auto u=CommonSourceEyeUV(unequal[i],common,src,w,h);
            assert(u.bx>=u.loX&&u.bx+u.sx<=u.hiX&&u.by>=u.loY&&u.by+u.sy<=u.hiY);
            for(double tx:{-.6,0.,.6})for(double ty:{-.5,0.,.5}){
                auto lens=NativeProjection(unequal[i]);
                double x=(lens.sx*tx+lens.cx+1)*.5,y=(1-(lens.sy*ty+lens.cy))*.5;
                double sourceX=(u.bx+u.sx*x-.5*src)*2,sourceY=u.by+u.sy*y;
                assert(near(sourceX,(proj.sx*tx+1)*.5));
                assert(near(sourceY,(1-proj.sy*ty)*.5));
                assert(near((sourceX*2-1)/proj.sx,tx));
                assert(near((1-sourceY*2)/proj.sy,ty));
            }
        }
    }
    // Actual zoom-out: hold source projection fixed, independently widen
    // scene rays sampled into the physical lens raster. A source ray at
    // tangent t appears at physical tangent t/scale, not t (old cancellation).
    const auto wideSource=CommonSourceCoverage(unequal,kMaxViewScale);
    const auto wideProj=CommonSourceProjection(wideSource);
    const auto oldSource=CommonSourceCoverage(unequal);
    assert(near(wideSource.halfX/oldSource.halfX,kMaxViewScale));
    assert(near(wideSource.halfY/oldSource.halfY,kMaxViewScale));
    assert(near(ClampViewScale(1.3f,1.f),1.f));
    assert(near(ClampViewScale(5.f),kMaxViewScale));
    assert(near(ClampViewScale(.2f),1.f));
    for(float scale:{1.f,1.05f,1.2f,1.3f,1.35f}){
        for(unsigned w:{1920u,2160u,2880u}){
            const unsigned h=w==1920?1080:w==2160?1200:1600;
            for(bool zero:{false,true})for(unsigned i=0;i<2;++i){
                const unsigned src=zero?0:i;
                const auto u=CommonSourceEyeUV(unequal[i],wideSource,src,w,h,scale);
                const auto neutral=CommonSourceEyeUV(unequal[i],wideSource,src,w,h,1.f);
                assert(near(u.sx/neutral.sx,scale)&&near(u.sy/neutral.sy,scale));
                assert(u.bx>=u.loX&&u.bx+u.sx<=u.hiX&&u.by>=u.loY&&u.by+u.sy<=u.hiY);
                const auto lens=NativeProjection(unequal[i]);
                for(double tx:{-.6,0.,.6})for(double ty:{-.5,0.,.5}){
                    // Given a scene ray, solve where it lands on the actual lens.
                    const double srcX=.5*src+.25*(wideProj.sx*tx+1.);
                    const double srcY=(1.-wideProj.sy*ty)*.5;
                    const double x=(srcX-u.bx)/u.sx,y=(srcY-u.by)/u.sy;
                    const double actualX=(2*x-1-lens.cx)/lens.sx;
                    const double actualY=(1-2*y-lens.cy)/lens.sy;
                    assert(near(actualX,tx/scale));assert(near(actualY,ty/scale));
                }
            }
        }
    }
    // Neutral fallback must use the exact old source projection and UVs.
    for(unsigned i=0;i<2;++i){
        auto old=CommonSourceEyeUV(unequal[i],oldSource,i,2160,1200);
        auto restored=CommonSourceEyeUV(unequal[i],CommonSourceCoverage(unequal,1.f),i,2160,1200,1.f);
        assert(near(old.sx,restored.sx)&&near(old.sy,restored.sy)&&near(old.bx,restored.bx)&&near(old.by,restored.by));
    }
    double fx=0,fy=0;
    auto d=RelativeMouse({0,0},{10,5},8,8,fx,fy);assert(d.valid&&d.x==80&&d.y==-40);
    d=RelativeMouse({179,0},{-179,-5},8,8,fx,fy);assert(d.valid&&d.x==16&&d.y==40);
    d=RelativeMouse({0,0},{-10,-5},8,8,fx,fy);assert(d.valid&&d.x==-80&&d.y==40);
    d=RelativeMouse({0,0},{80,0},8,8,fx,fy);assert(!d.valid&&fx==0&&fy==0);
    d=RelativeMouse({0,0},{0.0625,0.0625},8,8,fx,fy);assert(d.valid&&d.x==0&&d.y==0);
    d=RelativeMouse({0.0625,0.0625},{0.125,0.125},8,8,fx,fy);assert(d.valid&&d.x==1&&d.y==-1);
    auto l=DirectSbsUV(0,2160,1200,0,1),r=DirectSbsUV(1,2160,1200,0,1);
    assert(near(l.bx,0)&&near(l.sx,.5)&&near(r.bx,.5)&&near(r.sx,.5));
    assert(near(FromForward(0,0,-1).yaw,0));assert(near(FromForward(1,0,0).yaw,90));
    assert(near(FromForward(-1,0,0).yaw,-90));assert(near(FromForward(0,0.5,-std::sqrt(.75)).pitch,30));
    assert(near(WrapDegrees(-179-179),2));assert(near(WrapDegrees(179-(-179)),-2));
    std::puts("Stereo projection, actual independent zoom-out, eye centers, head input signs and fractional counts: PASS");
}
