// Portable diagnostics for short sampling windows. Never alter the guest camera or infer a velocity
// texture from its format. Matrices use column vectors internally, in row-major storage.
#ifndef VKA_TEMPORAL_H
#define VKA_TEMPORAL_H
#include <math.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    float m[16], focal[2], center[2], a, b;
    int projection;
} vt_camera;

static inline int vt_finite(float x) {
    uint32_t u; memcpy(&u, &x, 4);
    return (u & 0x7f800000u) != 0x7f800000u;
}
static inline float vt_dot(const float *a, const float *b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}
// Perspective P * rigid transform. The XYZ part of clip W has unit length. Z is parallel to
// it, while X and Y become orthogonal after subtracting their off-axis projection terms.
static inline int vt_decode(const float *src, int transpose, float aspect, vt_camera *c) {
    float *m = c->m, *w = m+12, axes[2][3];
    for (int i = 0; i < 16; i++) {
        float x = src[transpose ? 4*(i%4)+i/4 : i];
        if (!vt_finite(x) || fabsf(x) > 1e7f) return 0;
        m[i] = x;
    }
    float ww = vt_dot(w,w);
    if (fabsf(ww-1) > 0.004f) return 0;
    c->a = vt_dot(m+8,w)/ww; c->b = m[11]-c->a*w[3];
    if (fabsf(c->a) > 2.1f || fabsf(c->b) < 1e-5f || fabsf(c->b) > 1000) return 0;
    for (int k = 0; k < 3; k++) if (fabsf(m[8+k]-c->a*w[k]) > 0.001f) return 0;
    for (int j = 0; j < 2; j++) {
        c->center[j] = vt_dot(m+4*j,w)/ww;
        if (fabsf(c->center[j]) > 0.1f) return 0;
        for (int k = 0; k < 3; k++) axes[j][k] = m[j*4+k]-c->center[j]*w[k];
        c->focal[j] = sqrtf(vt_dot(axes[j],axes[j]));
        if (c->focal[j] < 0.15f || c->focal[j] > 16) return 0;
    }
    if (fabsf(c->focal[1]/c->focal[0]-aspect) > 0.08f*aspect ||
        fabsf(vt_dot(axes[0],axes[1])) > 0.002f*c->focal[0]*c->focal[1]) return 0;
    c->projection = fabsf(w[0])+fabsf(w[1])+fabsf(w[3])+fabsf(m[3])+fabsf(m[7])+fabsf(m[1])+fabsf(m[4]) < 1e-5f;
    return 1;
}
// Compute previous clip from current clip in double precision. No assumptions about depth range.
static inline int vt_reproject(const vt_camera *cur, const vt_camera *prev, float *out) {
    double a[4][8];
    for (int i=0; i<4; i++) for (int j=0; j<4; j++) {
        a[i][j] = cur->m[i*4+j]; a[i][j+4] = (i==j);
    }
    for (int j=0; j<4; j++) {
        int p=j;
        for (int i=j+1; i<4; i++) if (fabs(a[i][j]) > fabs(a[p][j])) p=i;
        if (fabs(a[p][j]) < 1e-9) return 0;
        double v=a[p][j];
        for (int k=0; k<8; k++) { double t=a[p][k]; a[p][k]=a[j][k]; a[j][k]=t/v; }
        for (int i=0; i<4; i++) if (i!=j) {
            v=a[i][j]; for (int k=0; k<8; k++) a[i][k]-=v*a[j][k];
        }
    }
    for (int i=0; i<4; i++) for (int j=0; j<4; j++) {
        double v=0; for (int k=0; k<4; k++) v+=(double)prev->m[i*4+k]*a[k][j+4];
        out[4*i+j]=(float)v;
        if (!vt_finite(out[4*i+j]) || fabs(v)>1e6) return 0;
    }
    return 1;
}
// Conjugate the clip transform with the raster-to-clip Y reflection.
// Both the input and the output change basis, including Y-dependent Z and W.
static inline void vt_raster_matrix(float tr[16], int flip_y) {
    if (!flip_y) return;
    for (int i=0;i<4;i++) if (i!=1) {
        tr[4+i]=-tr[4+i];
        tr[4*i+1]=-tr[4*i+1];
    }
}
static inline int vt_hud(int output, int blended, int depth_test, int depth_write, int small) {
    // Return a score only. A compositing pass, cutscene or full-screen effect can also score highly.
    return output ? 2*!!blended + !depth_test + !depth_write + !!small : 0;
}
static inline float vt_half(uint16_t h) {
    int e=(h>>10)&31, m=h&1023;
    float v=e==31 ? NAN : ldexpf((float)(e ? 1024+m : m), e ? e-25 : -24);
    return h&32768 ? -v : v;
}
// Camera-only reference. Pixels in the active viewport, previous minus current, Y down.
// A jitter sequence is a proposal until the rasterizer actually used that phase.
static inline float vt_radical(unsigned i, unsigned base) {
    float x=0, f=1;
    while (i) { f/=base; x+=f*(i%base); i/=base; }
    return x;
}
static inline void vt_halton(unsigned phase, unsigned phases, float j[2]) {
    unsigned i=phase%(phases?phases:1)+1;
    j[0]=vt_radical(i,2)-.5f; j[1]=vt_radical(i,3)-.5f;
}
static inline int vt_motion(const float tr[16], float x, float y, float z, unsigned w, unsigned h,
                            float pixel[2], float *pz) {
    if (!w || !h || !vt_finite(z) || z<=0 || z>1 || !(x>=0 && x<w && y>=0 && y<h)) return 0;
    float v[4]={2*x/w-1,2*y/h-1,z,1}, p[4]={0};
    for (int i=0;i<4;i++) for (int k=0;k<4;k++) p[i]+=tr[i*4+k]*v[k];
    if (!(p[3]>1e-6f) || !vt_finite(p[3])) return 0;
    for (int i=0;i<3;i++) p[i]/=p[3];
    if (!(p[0]>=-1 && p[0]<1 && p[1]>=-1 && p[1]<1 && p[2]>0 && p[2]<=1)) return 0;
    pixel[0]=(p[0]-v[0])*.5f*w; pixel[1]=(p[1]-v[1])*.5f*h; *pz=p[2];
    return 1;
}
typedef struct {
    uint64_t frame, serial, generation;
    unsigned shot, layer, w, h;
} vt_view;
static inline int vt_same_view(const vt_view *a,const vt_view *b) {
    return a->frame+1==b->frame && a->shot==b->shot && a->serial && a->serial==b->serial &&
        a->generation && a->generation==b->generation && a->layer==b->layer &&
        a->w && a->h && a->w==b->w && a->h==b->h;
}
#endif
