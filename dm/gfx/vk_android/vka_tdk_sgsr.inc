// Track a potential pre-overlay writer through the actual sampled views.
// No game-specific IDs, shader keys or fixed pass numbers.
#ifndef TD_TEST_MOTION
#include "vka_tdk_sgsr_gpu.inc"
#endif
typedef struct {
    uint64_t serial,dst;
    unsigned gen,dgen,producer,reader,composite,hud,reset,copies,chain;
    const char *reason;
    int dispatched;
} ts_slot;
static ts_slot ts_slots[TD_COUNT];
static unsigned ts_owner[TV_PLANES],ts_last,ts_chain;
// Slot+1 of the latest dispatched output that failed validation. Reports write
// it after the fence (the completion thread); the next recorded dispatch reads
// it and starts a new history instead of accumulating the rejected one.
static unsigned ts_failed;
static int ts_full;
static vka_tdk_view ts_input;

static void ts_draw(int candidate) {
    ts_full=candidate;
    ts_input=(vka_tdk_view){0};
    if (!candidate || !td.sent || td.draws!=td.pass_start+1 || R.ncolor!=1 ||
        R.area.extent.width!=TS_X || R.area.extent.height!=TS_Y) return;
    const vka_res *src=NULL;
    for (int j=0;j<g_wk.n[1];j++) {
        const vka_res *r=&g_wk.r[1][j];
        if (r->what==VKA_R_IMG) return;
        if (r->what!=VKA_R_TEX) continue;
        if (src) return;
        src=r;
    }
    if (!src) return;
    for (unsigned j=0;j<g_w.n;j++) {
        const VkWriteDescriptorSet *w=&g_w.w[j];
        if (w->dstBinding==src->binding && w->dstArrayElement==src->elem &&
            w->descriptorType==src->desc && w->pImageInfo) {
            vka_tex_tdk_view(src->tid,w->pImageInfo->imageView,&ts_input);
            return;
        }
    }
}
static void ts_end(void) {
    if (!td.sent || !tdw.step || !td_used) return;
    unsigned i=td_used-1,plane=i%TV_PLANES;
    td_snapshot *s=&td_queue[i];
    if (!s->motion_pass || s->job.v.frame!=tdw.frame || s->job.v.w!=TS_W || s->job.v.h!=TS_H) return;
    ts_slot *a=&ts_slots[i];
    int single=ts_full && td.draws==td.pass_start+1;
    int clean=R.ncolor==1 && !R.swrite && !(R.c_dc&1) && !td.level && !td.base &&
        R.cnl[0]==1 && !R.area.offset.x && !R.area.offset.y && td.serial && td.generation;
    const tc_sample *v=&tc.views[0];
    if (!a->reader && clean && single && !R.df && v->img && v->fmt==VK_FORMAT_B10G11R11_UFLOAT_PACK32 &&
        v->w==TS_W && v->h==TS_H) {
        if (++a->copies>3) { a->reason="ambiguous"; return; }
        if (!ts_gpu.store.buf && !vka_static(4ull*TS_RING+TD_COUNT*TS_BYTES,
                V.props.limits.minStorageBufferOffsetAlignment<8?8:V.props.limits.minStorageBufferOffsetAlignment,&ts_gpu.store)) { a->reason="memory"; return; }
        VkBufferImageCopy copy={.bufferOffset=ts_gpu.store.off+4ull*plane*TS_N,
            .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={TS_W,TS_H,1}};
        vka_barrier(g_cb);
        vk.vkCmdCopyImageToBuffer(g_cb,v->img,VK_IMAGE_LAYOUT_GENERAL,ts_gpu.store.buf,1,&copy);
        vka_barrier(g_cb);
        ts_owner[plane]=i+1;
        s->touched=td_tmp.touched=1;
        a->serial=v->serial; a->gen=v->generation; a->producer=td.passes;
        return;
    }
    if (!a->producer || a->hud) return;
    int output=clean && R.area.extent.width==TS_X && R.area.extent.height==TS_Y &&
        (R.cf[0]==VK_FORMAT_R8G8B8A8_SRGB || R.cf[0]==VK_FORMAT_R8G8B8A8_UNORM);
    const vka_tdk_view *x=&ts_input;
    int exact=output && single && x->aspect==VK_IMAGE_ASPECT_COLOR_BIT && !x->mip && !x->layer &&
        x->levels==1 && x->layers==1;
    if (!a->reader && exact && td.passes==a->producer+1 && x->serial==a->serial && x->generation==a->gen &&
        x->w==TS_W && x->h==TS_H && x->storage==VK_FORMAT_B10G11R11_UFLOAT_PACK32 && x->format==x->storage) {
        a->reader=td.passes; a->dst=td.serial; a->dgen=td.generation;
    } else if (a->reader && !a->composite && exact && x->serial==a->dst && x->generation==a->dgen &&
               x->w==TS_X && x->h==TS_Y && (x->format==VK_FORMAT_R8G8B8A8_SRGB || x->format==VK_FORMAT_R8G8B8A8_UNORM)) {
        a->composite=td.passes; a->dst=td.serial; a->dgen=td.generation;
    } else if (a->reader && td.serial==a->dst) {
        if (output && a->composite && td.generation==a->dgen && td.hud_hits &&
            td.hud_first==td.pass_start+1 && !td.hud_after) a->hud=td.passes;
        else a->reason="rewrite";
    }
}
static const char *ts_gate(unsigned i,const tv_push *pc) {
    const ts_slot *a=&ts_slots[i];
    if (pc->w!=TS_W || pc->h!=TS_H) return "viewport";
    if (a->reason) return a->reason;
    if (!a->producer) return "color";
    if (!a->reader) return "reader";
    if (ts_owner[i%TV_PLANES]!=i+1) return "expired";
    if (td_queue[i].last_write>=a->producer) return "depth_order";
    if (!a->composite) return "composite";
    if (!a->hud) return "hud";
    return NULL;
}
static void ts_run(unsigned i,const tv_push *pc) {
    ts_slot *a=&ts_slots[i];
    a->reason=ts_gate(i,pc);
    if (a->reason) return;
    a->reset=ts_last!=i || td_queue[i].job.v.frame!=td_queue[i-1].job.v.frame+1 ||
        a->serial!=ts_slots[i-1].serial || a->gen!=ts_slots[i-1].gen ||
        __atomic_load_n(&ts_failed,__ATOMIC_ACQUIRE)>ts_chain;
    if (a->reset) ts_chain=i;
    a->chain=ts_chain;
    if (!ts_dispatch(g_cb,i,pc,a->reset)) { a->reason="resources"; return; }
    a->dispatched=1;
    ts_last=i+1;
}
static const char *ts_report(unsigned i,const char *motion) {
    const ts_slot *a=&ts_slots[i];
    const td_snapshot *s=&td_queue[i];
    const char *gate=motion?motion:a->reason;
    unsigned valid=0,reject=0,used=0,bad=0;
    double sum=0,luma=0,delta=0,peak=0,clip=0,times[3]={0};
    int timed=0;
    if (!gate && a->dispatched) {
        timed=ts_times(i,times);
        for (unsigned j=0;j<TS_GRID;j++) {
            uint16_t p[4];
            memcpy(p,ts_gpu.store.ptr+4ull*TS_RING+i*TS_BYTES+j*8,8);
            float r=vt_half(p[0]),g=vt_half(p[1]),b=vt_half(p[2]),h=vt_half(p[3]);
            uint32_t pair[2],o=TS_RING+i*(TS_BYTES/4)+2*(TS_GRID+j);
            memcpy(pair,ts_gpu.store.ptr+4ull*o,8);
            float dy=vt_half(pair[0]&65535),dc=vt_half(pair[0]>>16);
            if (pair[1]!=(0x5a000000u|o) || !(dy>=0 && vt_finite(dy) && dc>=0 && dc<=1) ||
                ((a->reset || h<0) && dy!=0) || !(r>=0 && r<=1 && g>=0 && g<=1 && b>=0 && b<=1 && (h==-1 || (h>=0 && h<=1))) ||
                (a->reset && h>0)) { bad++; continue; }
            delta+=dy; clip+=dc; if (dy>peak) peak=dy;
            valid++; luma+=(r+2*g+b)*.25;
            if (h<0) reject++;
            else { sum+=h; used+=h>0; }
        }
        gate=bad?"validation":"ok";
        if (bad) {
            unsigned seen=__atomic_load_n(&ts_failed,__ATOMIC_RELAXED);
            while (seen<i+1 && !__atomic_compare_exchange_n(&ts_failed,&seen,i+1,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED)) {}
        } else if (!a->reset && __atomic_load_n(&ts_failed,__ATOMIC_ACQUIRE)>a->chain) {
            // Recorded before the failure was known: its history holds the
            // rejected output of an earlier frame of the same chain.
            gate="history";
        }
    }
    VLOG("tdk: sgsr ns=%llu tid=%d phase=%u f=%llu gate=%s src=%llu gen=%u producer=%u reader=%u composite=%u hud=%u reset=%u out=1920x1080 jitter=zero grid=%u bad=%u reject=%u used=%u history=%.7g luma=%.7g delta_y=%.7g peak_y=%.7g clip=%.7g timed=%d convert_us=%.3f activate_us=%.3f upscale_us=%.3f",
        td_time(),(int)gettid(),s->job.v.shot,(unsigned long long)s->job.v.frame,gate?gate:"missing",
        (unsigned long long)a->serial,a->gen,a->producer,a->reader,a->composite,a->hud,a->reset,
        valid,bad,reject,used,valid?sum/valid:0,valid?luma/valid:0,valid?delta/valid:0,peak,valid?clip/valid:0,timed,times[0],times[1],times[2]);
    return gate;
}
