#include "tdk_witness.h"
// Diagnostic producer. The renderer never consumes an unverified field.
// Replay makes an early camera estimate from two distinct CPU-visible VS.
// A fence callback checks the same bytes and final GPU vote independently.
static int tv_same(const vt_camera *a,const vt_camera *b) {
    for (unsigned i=0;i<16;i++) if (!(fabsf(a->m[i]-b->m[i])<=1e-6f)) return 0;
    return 1;
}
static void tv_candidate(td_snapshot *s,const uint8_t *data,unsigned j) {
    if (s->sources>=2 || !s->reverse || s->motion_pass) return;
    vp_range *r=&s->job.ranges[j];
    if (s->sources && r->shader==s->job.ranges[s->slot[0]].shader) return;
    vt_camera first={0};
    unsigned n=0;
    for (unsigned off=0;off+64<=r->bytes;off+=16) {
        float m[16]; memcpy(m,data+off,sizeof m);
        for (int t=0;t<2;t++) {
            vt_camera c;
            if (!vt_decode(m,t,(float)s->job.v.w/s->job.v.h,&c) || c.projection || c.b<=0 || c.a>0) continue;
            first=c; n++;
        }
    }
    if (n!=1 || (s->sources && !tv_same(&s->early,&first))) return;
    s->early=first; s->slot[s->sources++]=j;
}
#if defined(__ANDROID__) || defined(TD_TEST_MOTION)
#include "vka_tdk_motion_gpu.inc"
static void tv_invalidate_push(void);
static struct {
    vt_camera camera;
    vt_view view;
    unsigned plane,flip_y;
} tv_prev;
static void tv_record(td_snapshot *s,unsigned idx) {
    vp_job *p=&s->job;
    unsigned w=p->v.w,h=p->v.h;
    s->motion_pass=td.passes;
    if (!s->reverse || !vka_depth_zero() || s->fmt!=VK_FORMAT_D24_UNORM_S8_UINT || w>1920 || h>1080) {
        s->reason="unsupported"; return;
    }
    if (s->sources<2) { s->reason="cpu"; return; }
    if (!tv_create(w,h)) { s->reason="resources"; return; }
    unsigned plane=tv_prev.plane^1u;
    tv_push pc={.w=w,.h=h,.current=plane*tv_gpu.pixels,.previous=tv_prev.plane*tv_gpu.pixels,
        .field=2*tv_gpu.pixels,.sample_base=4*tv_gpu.pixels+idx*TV_SAMPLE_WORDS,
        .stamp=0x54400000u|(idx<<10),.flip_y=s->flip_y};
    VkBufferImageCopy copy={.bufferOffset=tv_gpu.store.off+4ull*pc.current,
        .imageSubresource={VK_IMAGE_ASPECT_DEPTH_BIT,0,p->v.layer,1},.imageExtent={w,h,1}};
    // td_end already serialized prior reads on this ordered replay queue.
    vk.vkCmdCopyImageToBuffer(g_cb,p->depth,VK_IMAGE_LAYOUT_GENERAL,tv_gpu.store.buf,1,&copy);
    if (tv_prev.flip_y!=s->flip_y || !vt_same_view(&tv_prev.view,&p->v)) s->reason="reset";
    else if (!vt_reproject(&s->early,&tv_prev.camera,pc.row)) s->reason="inverse";
    else {
        vka_barrier(g_cb);
        tv_dispatch(g_cb,&pc);
        tv_invalidate_push();
        VkMemoryBarrier host={VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
        vk.vkCmdPipelineBarrier(g_cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,
            1,&host,0,NULL,0,NULL);
        s->sample=tv_gpu.store.ptr+4ull*pc.sample_base;
        s->stamp=pc.stamp;
        s->reason="computed";
    }
    tv_prev.camera=s->early; tv_prev.view=p->v; tv_prev.plane=plane; tv_prev.flip_y=s->flip_y;
}
#else
static void tv_record(td_snapshot *s,unsigned idx) { (void)idx; s->motion_pass=td.passes; s->reason="mock"; }
#endif
static void tv_report(const td_snapshot *a,const td_snapshot *b,unsigned common) {
    const vp_job *x=&a->job,*y=&b->job;
    float tr[16];
    const char *gate=!b->sample?(b->reason?b->reason:"no_mrt"):
        !vt_same_view(&x->v,&y->v) || a->flip_y!=b->flip_y || a->discontinuity || b->discontinuity?"view":
        !a->confirmed || !b->confirmed || common<2?"unconfirmed":
        !vt_reproject(&y->camera,&x->camera,tr)?"inverse":"ok";
    unsigned n=0,counts[5]={0},tested=0,bad=0;
    unsigned both[2]={0},wins[2]={0},losses[2]={0},ties_ok[2]={0},dilated=0;
    double mag=0; float worst=0;
    if (!strcmp(gate,"ok")) {
        vt_raster_matrix(tr,b->flip_y);
        for (unsigned v=16;v<y->v.h;v+=32) for (unsigned u=16;u<y->v.w;u+=32) {
            const uint8_t *p=b->sample+16*((v>>5)*64+(u>>5));
            float data[3]; uint32_t tag;
            memcpy(data,p,12); memcpy(&tag,p+12,4);
            unsigned state=tag&7u, controls[2]={(tag>>3)&7u,(tag>>6)&7u};
            if ((tag&~1023u)!=b->stamp || state>4 || controls[0]>4 || controls[1]>4 ||
                !vt_finite(data[0]) || !vt_finite(data[1]) || !vt_finite(data[2])) { bad++; continue; }
            dilated+=(tag>>9)&1u;
            // Compare only positions testable by both hypotheses.
            for (int k=0;k<2;k++) if (state>=3 && controls[k]>=3) {
                both[k]++;
                wins[k]+=state==3 && controls[k]==4;
                losses[k]+=state==4 && controls[k]==3;
                ties_ok[k]+=state==3 && controls[k]==3;
            }
            n++; counts[state]++;
            if (state>=2) {
                float mv[2],pz;
                if (!vt_motion(tr,u+.5f,v+.5f,data[2],y->v.w,y->v.h,mv,&pz)) {bad++;continue;}
                float e=hypotf(data[0]-mv[0],data[1]-mv[1]);
                if (e>worst) worst=e;
                tested++; mag+=hypotf(data[0],data[1]);
            }
        }
        if (bad || !tested || worst>.05f) gate="validation";
    }
    unsigned rows=0;
    if (!strcmp(gate,"ok")) for (unsigned v=16;v<y->v.h;v+=160) {
        char out[TV_ROW_BYTES];
        if (!tv_row(b->sample,y->v.w,v,b->stamp,out)) { gate="witness"; break; }
        VLOG("tdk: witness ns=%llu tid=%d phase=%u f=%llu y=%u data=%s",td_time(),(int)gettid(),
             y->v.shot,(unsigned long long)y->v.frame,v,out);
        rows++;
    }
    VLOG("tdk: motion ns=%llu tid=%d phase=%u f=%llu prev=%llu gate=%s pass=%u pixels=%u samples=%u undefined=%u outside=%u edge=%u agree=%u mismatch=%u checked=%u invalid=%u max_error_px=%.7g length_px=%.7g flip_y=%u dilated=%u alt_n=%u alt_win=%u alt_loss=%u alt_both_ok=%u still_n=%u still_win=%u still_loss=%u still_both_ok=%u rows=%u",
        td_time(),(int)gettid(),y->v.shot,(unsigned long long)y->v.frame,(unsigned long long)x->v.frame,
        gate,b->motion_pass,b->sample?y->v.w*y->v.h:0,n,counts[0],counts[1],counts[2],counts[3],counts[4],
        tested,bad,worst,tested?mag/tested:0,b->flip_y,dilated,both[0],wins[0],losses[0],ties_ok[0],
        both[1],wins[1],losses[1],ties_ok[1],rows);
}
