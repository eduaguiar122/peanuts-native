// Regression tests for the diagnostic math. No game data or Vulkan driver required.
#include <assert.h>
#include <stdio.h>
#include "../../gfx/vk_android/vka_temporal.h"
static int nearf32(float x, float y) { return fabsf(x-y)<0.0001f; }
static void project(const float *m,const float *v,float *out) {
    for (int i=0;i<4;i++) {
        out[i]=0;
        for (int j=0;j<4;j++) out[i]+=m[4*i+j]*v[j];
    }
}
int main(void) {
    const float aspect=16.f/9;
    float p[]={1,0,0,0, 0,aspect,0,0, 0,0,1.001f,-.1f, 0,0,1,0};
    vt_camera a,b,t; float inv[16],tr[16];
    assert(vt_decode(p,0,aspect,&a) && a.projection);
    assert(vt_reproject(&a,&a,inv));
    for (int i=0;i<16;i++) assert(nearf32(inv[i],(float)(i%5==0)));
    p[2]=.25f/720; p[6]=-.375f/405;
    for (int i=0;i<16;i++) tr[(i%4)*4+i/4]=p[i];
    assert(vt_decode(tr,1,aspect,&t));
    assert(nearf32(t.center[0]*720,.25f) && nearf32(t.center[1]*405,-.375f));
    // View translation and rotation. Orthogonality alone cannot distinguish MVP from VP.
    float m[]={0,0,-1,1, 0,aspect,0,-2, 1.001f,0,0,2.903f, 1,0,0,3};
    assert(vt_decode(m,0,aspect,&b) && !b.projection);
    assert(vt_reproject(&b,&a,inv));
    float v[]={1,2,4,1}, cur[4], expected[4], mapped[4];
    project(m,v,cur); project(a.m,v,expected); project(inv,cur,mapped);
    for (int i=0;i<4;i++) assert(nearf32(expected[i],mapped[i]));
    p[10]=0; p[11]=.1f;
    assert(vt_decode(p,0,aspect,&b) && b.b>0); // reversed infinite projection
    p[5]=1; assert(!vt_decode(p,0,aspect,&b));
    p[5]=aspect; p[0]=NAN; assert(!vt_decode(p,0,aspect,&b));
    p[0]=1; p[14]=0; p[15]=1; assert(!vt_decode(p,0,aspect,&b));
    memset(&b,0,sizeof b); assert(!vt_reproject(&b,&a,inv));
    assert(vt_hud(1,1,0,0,1)==5 && vt_hud(0,1,0,0,1)==0 && vt_hud(1,0,1,1,0)==0);
    assert(vt_half(0x3c00)==1.f && vt_half(0xb800)==-.5f && vt_half(1)>0 && !vt_finite(vt_half(0x7c00)));
    float j[2],mv[2],pz;
    vt_halton(0,8,j); assert(nearf32(j[0],0) && nearf32(j[1],-1.f/6));
    vt_halton(9,8,j); assert(nearf32(j[0],-.25f) && nearf32(j[1],1.f/6));
    for (int x=-2;x<=2;x++) for (int y=-2;y<=2;y++) {
        float tx[16]={1,0,0,x/672.f, 0,1,0,y/378.f, 0,0,1,0, 0,0,0,1};
        assert(vt_motion(tx,672,378,.5f,1344,756,mv,&pz));
        assert(nearf32(mv[0],x) && nearf32(mv[1],y) && nearf32(pz,.5f));
        assert(!vt_motion(tx,1,2,0,1344,756,mv,&pz));
        assert(!vt_motion(tx,1344,2,.2f,1344,756,mv,&pz));
        tx[15]=-1; assert(!vt_motion(tx,1,2,.5f,1344,756,mv,&pz));
    }
    vt_view one={8,123,44,1,0,1344,756}, two=one; two.frame++;
    assert(vt_same_view(&one,&two));
    two.w=1360; assert(!vt_same_view(&one,&two)); two.w=one.w;
    two.layer++; assert(!vt_same_view(&one,&two)); two.layer--;
    two.generation++; assert(!vt_same_view(&one,&two)); two.generation--;
    two.serial++; assert(!vt_same_view(&one,&two)); two.serial--;
    two.shot++; assert(!vt_same_view(&one,&two)); two.shot--;
    two.frame++; assert(!vt_same_view(&one,&two));
    puts("t_android_temporal: ok");
}
