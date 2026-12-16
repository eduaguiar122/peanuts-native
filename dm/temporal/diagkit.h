// Portable capture policy. No guest ABI, title IDs, Vulkan or platform services.
#ifndef DM_TEMPORAL_DIAGKIT_H
#define DM_TEMPORAL_DIAGKIT_H
#include <math.h>
#include <stdint.h>

enum { TD_PHASES=4, TD_FRAMES=64, TD_PATCH=9, TD_POINTS=45 };
typedef struct { uint64_t frame; unsigned phase, step, seen; } td_window;
// The launcher sends the mode and phase atomically in a single control line.
// 1..4 = private reconstruction (legacy), 11..14 = motion control.
static inline unsigned td_phase(unsigned request) {
    return request>10 && request<=10+TD_PHASES ? request-10 : request;
}
// One calibration frame followed by 64 samples per trigger. A replay frame,
// not a display refresh or an interpolated present, advances the window.
static inline int td_next(td_window *w, uint64_t frame, unsigned request) {
    if (w->seen && frame==w->frame) return 0;
    w->frame=frame; w->seen=1;
    if (request>0 && request<=TD_PHASES && request>w->phase && (!w->phase || w->step>=TD_FRAMES)) {
        w->phase=request; w->step=0;
    } else if (w->phase && w->step<=TD_FRAMES) w->step++;
    return w->phase && w->step<=TD_FRAMES;
}
typedef struct { unsigned w,h,fmt,colors,draws; uint64_t shader; } td_pass;
static inline unsigned td_score(td_pass p) {
    // Square and portrait targets are shadow or cube faces, never the landscape scene.
    if (!p.draws || p.w<128 || p.h<72 || p.w<=p.h) return 0;
    // Favor scene prepasses over G-buffer draws, leaving the latter as fallback.
    unsigned s=p.draws>256?256:p.draws;
    if (p.w>p.h && p.w<3*p.h) s+=120;
    if (p.w>=640 && p.h>=360) s+=80;
    if (!p.colors && p.draws>=6) s+=320;
    return s;
}
static inline int td_like(td_pass a, td_pass b) {
    return a.w==b.w && a.h==b.h && a.fmt==b.fmt && a.colors==b.colors &&
           a.shader && a.shader==b.shader;
}
// Test the predicted previous depth in the local footprint. Reject ambiguous
// discontinuities instead of manufacturing subpixel accuracy from a flat patch.
enum {TD_OUTSIDE, TD_UNDEFINED, TD_EDGE, TD_AGREE, TD_MISMATCH};
static inline unsigned td_check(const float *patch,float dx,float dy,float z,float *error) {
    float x=dx+4,y=dy+4;
    if (!(x>=0 && x<8 && y>=0 && y<8)) return TD_OUTSIDE;
    unsigned i=(unsigned)y*TD_PATCH+(unsigned)x;
    float a=patch[i],b=patch[i+1],c=patch[i+TD_PATCH],d=patch[i+TD_PATCH+1];
    if (!(a>0 && b>0 && c>0 && d>0 && a<=1 && b<=1 && c<=1 && d<=1 && z>0 && z<=1)) return TD_UNDEFINED;
    float lo=fminf(fminf(a,b),fminf(c,d)),hi=fmaxf(fmaxf(a,b),fmaxf(c,d));
    if (hi-lo>0.04f*hi+1e-5f) return TD_EDGE;
    x-=floorf(x); y-=floorf(y);
    float pred=(1-y)*((1-x)*a+x*b)+y*((1-x)*c+x*d);
    *error=fabsf(pred-z);
    return *error<.01f*z+1e-5f?TD_AGREE:TD_MISMATCH;
}
// D24 reverse Z, compared at the same location in two passes of ONE frame.
// Zero is the clear value. Use integer thresholds to avoid fast-math drift.
enum { TD_CLEAR, TD_APPEARED, TD_GONE, TD_EQUAL, TD_SMALL, TD_NEARER, TD_FARTHER, TD_CLASSES };
static inline unsigned td_zclass(uint32_t a, uint32_t b) {
    a &= 0xffffffu; b &= 0xffffffu;
    if (!a) return b ? TD_APPEARED : TD_CLEAR;
    if (!b) return TD_GONE;
    if (a==b) return TD_EQUAL;
    uint32_t hi=a>b?a:b, delta=hi-(a>b?b:a);
    if (100000ull*delta<=1000ull*hi+0xffffffu) return TD_SMALL;
    return b>a ? TD_NEARER : TD_FARTHER;
}
#endif
