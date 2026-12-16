#include "tdk_witness.h"
// Diagnostic producer. The renderer never consumes an unverified field.
// Replay keeps the CPU-visible estimate as a control only.
// The dispatch uses the matching GPU votes published after both fences.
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
typedef struct {
    const uint8_t *sample;
    unsigned stamp,common;
    const char *reason;
} tv_result;
static void tv_report(const td_snapshot *,const td_snapshot *,unsigned,const tv_result *);
#if defined(__ANDROID__) || defined(TD_TEST_MOTION)
#ifndef TD_TEST_MOTION
#include "vka_tdk_motion_gpu.inc"
#include "vka_tdk_sgsr.inc"
#endif
static void tv_invalidate_push(void);
// Replay owns the depth ring. Fence callbacks publish immutable camera votes.
// A result owns a separate witness slot until its second fence completes.
static unsigned tv_owner[TV_PLANES],tv_next=1,tv_queued,tv_sent;
static tv_result tv_results[TD_COUNT];
static unsigned tv_pending[TD_COUNT];
static void tv_record(td_snapshot *s,unsigned idx) {
    vp_job *p=&s->job;
    unsigned w=p->v.w,h=p->v.h;
    s->motion_pass=td.passes;
    if (!s->reverse || !vka_depth_zero() || s->fmt!=VK_FORMAT_D24_UNORM_S8_UINT || w>1920 || h>1080) {
        s->reason="unsupported"; return;
    }
    if (!tv_create(w,h)) { s->reason="resources"; return; }
    unsigned plane=idx%TV_PLANES;
    VkBufferImageCopy copy={.bufferOffset=tv_gpu.store.off+4ull*plane*tv_gpu.pixels,
        .imageSubresource={VK_IMAGE_ASPECT_DEPTH_BIT,0,p->v.layer,1},.imageExtent={w,h,1}};
    vk.vkCmdCopyImageToBuffer(g_cb,p->depth,VK_IMAGE_LAYOUT_GENERAL,tv_gpu.store.buf,1,&copy);
    tv_owner[plane]=idx+1;
    s->reason="deferred";
}
static void tv_done(void *arg) {
    tv_result *r=arg;
    unsigned i=(unsigned)(r-tv_results);
#ifdef __ANDROID__
    if (td_sgsr) ts_report(i,r->reason);
#endif
    tv_report(&td_queue[i-1],&td_queue[i],r->common,r);
}
static void tv_commit(uint64_t fence,int submitted) {
#ifdef __ANDROID__
    if (submitted && tv_next==TD_COUNT && ts_gpu.state==1) {
        ts_gpu.state=-1;
        vka_after(fence,ts_release_images,NULL);
    }
    if (!submitted && tv_sent<tv_queued) {
        ts_last=0;
        if (ts_gpu.state) ts_gpu.state=-1;
    }
#endif
    while (tv_sent<tv_queued) {
        tv_result *r=&tv_results[tv_pending[tv_sent++]];
        if (submitted) vka_after(fence,tv_done,r);
        else { r->sample=NULL; r->reason="submit"; tv_done(r); }
    }
}
static const char *tv_prepare(unsigned i,tv_push *pc,unsigned *common) {
    const td_snapshot *a=&td_queue[i-1],*b=a+1;
    const vp_job *x=&a->job,*y=&b->job;
    if (!vt_same_view(&x->v,&y->v) || a->origin!=b->origin || a->flip_y!=b->flip_y ||
        a->discontinuity || b->discontinuity) return "view";
    if (!a->reason || !b->reason) return "no_mrt";
    if (strcmp(a->reason,"deferred")) return a->reason;
    if (strcmp(b->reason,"deferred")) return b->reason;
    if (!x->valid || !y->valid) return "matrix";
    for (unsigned j=0;j<a->gpu_count;j++) for (unsigned k=0;k<b->gpu_count;k++)
        *common+=a->gpu_vs[j]==b->gpu_vs[k];
    if (*common<2) return "gpu_sources";
    unsigned prev=(i-1)%TV_PLANES,cur=i%TV_PLANES;
    if (tv_owner[prev]!=i || tv_owner[cur]!=i+1) return "expired";
    unsigned n=tv_gpu.pixels;
    *pc=(tv_push){.w=y->v.w,.h=y->v.h,.current=cur*n,.previous=prev*n,
        .field=TV_PLANES*n,.sample_base=(TV_PLANES+2)*n+i*TV_SAMPLE_WORDS,
        .stamp=0x54400000u|(i<<10),.flip_y=b->flip_y};
    return vt_reproject(&y->camera,&x->camera,pc->row)?NULL:"inverse";
}
// Called outside rendering, including after the last sampled frame. No waits.
// Never dispatch from the completion thread or reuse a stale depth plane.
static void tv_pump(void) {
    while (tv_next<td_sent) {
        unsigned i=tv_next;
        const td_snapshot *a=&td_queue[i-1],*b=a+1;
        if (a->failed || b->failed || a->job.v.shot!=b->job.v.shot) { tv_next++; continue; }
        if (!td_ready[i-1] || !td_ready[i]) return;
        tv_next++;
        tv_result *r=&tv_results[i];
        tv_push pc;
        r->reason=tv_prepare(i,&pc,&r->common);
        if (r->reason) { tv_done(r); continue; }
        vka_barrier(g_cb);
        tv_dispatch(g_cb,&pc);
        tv_invalidate_push();
        VkMemoryBarrier host={VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
        vk.vkCmdPipelineBarrier(g_cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,
            1,&host,0,NULL,0,NULL);
        vka_barrier(g_cb);
#ifdef __ANDROID__
        if (td_sgsr) ts_run(i,&pc);
#endif
        r->sample=tv_gpu.store.ptr+4ull*pc.sample_base;
        r->stamp=pc.stamp;
        tv_pending[tv_queued++]=i;
        return;
    }
}
#else
static void tv_record(td_snapshot *s,unsigned idx) { (void)idx; s->motion_pass=td.passes; s->reason="mock"; }
#endif
static void tv_report(const td_snapshot *a,const td_snapshot *b,unsigned common,const tv_result *result) {
    const vp_job *x=&a->job,*y=&b->job;
    float tr[16];
    const char *gate=!result->sample?(result->reason?result->reason:"no_mrt"):
        !vt_same_view(&x->v,&y->v) || a->flip_y!=b->flip_y || a->discontinuity || b->discontinuity?"view":
        a->gpu_count<2 || b->gpu_count<2 || common<2?"unconfirmed":
        !vt_reproject(&y->camera,&x->camera,tr)?"inverse":"ok";
    unsigned n=0,counts[5]={0},tested=0,bad=0;
    unsigned both[2]={0},wins[2]={0},losses[2]={0},ties_ok[2]={0},dilated=0;
    double mag=0; float worst=0;
    if (!strcmp(gate,"ok")) {
        vt_raster_matrix(tr,b->flip_y);
        for (unsigned v=16;v<y->v.h;v+=32) for (unsigned u=16;u<y->v.w;u+=32) {
            const uint8_t *p=result->sample+16*((v>>5)*64+(u>>5));
            float data[3]; uint32_t tag;
            memcpy(data,p,12); memcpy(&tag,p+12,4);
            unsigned state=tag&7u, controls[2]={(tag>>3)&7u,(tag>>6)&7u};
            if ((tag&~1023u)!=result->stamp || state>4 || controls[0]>4 || controls[1]>4 ||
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
        if (!tv_row(result->sample,y->v.w,v,result->stamp,out)) { gate="witness"; break; }
        VLOG("tdk: witness ns=%llu tid=%d phase=%u f=%llu y=%u data=%s",td_time(),(int)gettid(),
             y->v.shot,(unsigned long long)y->v.frame,v,out);
        rows++;
    }
    VLOG("tdk: motion ns=%llu tid=%d phase=%u f=%llu prev=%llu gate=%s gpu_common=%u pass=%u pixels=%u samples=%u undefined=%u outside=%u edge=%u agree=%u mismatch=%u checked=%u invalid=%u max_error_px=%.7g length_px=%.7g flip_y=%u dilated=%u alt_n=%u alt_win=%u alt_loss=%u alt_both_ok=%u still_n=%u still_win=%u still_loss=%u still_both_ok=%u rows=%u",
        td_time(),(int)gettid(),y->v.shot,(unsigned long long)y->v.frame,(unsigned long long)x->v.frame,
        gate,common,b->motion_pass,result->sample?y->v.w*y->v.h:0,n,counts[0],counts[1],counts[2],counts[3],counts[4],
        tested,bad,worst,tested?mag/tested:0,b->flip_y,dilated,both[0],wins[0],losses[0],ties_ok[0],
        both[1],wins[1],losses[1],ties_ok[1],rows);
}
