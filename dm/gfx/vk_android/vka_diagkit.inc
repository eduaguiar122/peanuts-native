// Temporal DiagKit. All discovery/recording on replay. Callbacks own immutable
// snapshots until publication. No waits, guest writes, external layer or file I/O.
#include "../../temporal/diagkit.h"
#include <unistd.h>
enum { TD_SEEK=16, TD_PREFIX=1024, TD_PRIMARY=TD_PREFIX*VP_BIND, TD_UB=2*TD_PRIMARY, TD_Z=TD_PATCH*TD_PATCH*4,
       TD_STENCIL=TD_POINTS*TD_Z, TD_PLANES=2, TD_PLANE=(TD_STENCIL+TD_POINTS*4+15)&~15,
       TD_ANCHOR=TD_UB+TD_PLANES*TD_PLANE, TD_SIZE=TD_ANCHOR+TD_PLANE,
       TD_COUNT=TD_FRAMES*TD_PHASES };
static unsigned long long td_time(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
    return (unsigned long long)ts.tv_sec*1000000000ull+ts.tv_nsec;
}
#define TDLOG(event,fmt,...) VLOG("tdk: " event " ns=%llu tid=%d phase=%u f=%llu " fmt,td_time(),(int)gettid(),tdw.phase,(unsigned long long)tdw.frame,__VA_ARGS__)
typedef struct {
    vp_job job;
    uint64_t hash[VP_BIND], submission[VP_BIND], depth_submit;
    unsigned at_pass[VP_BIND], first, last_write, planes, depth_off, touched, failed, discontinuity;
    // A second, distinct descriptor in the same pass is a control, never a voter.
    vp_range alternate[VP_BIND];
    unsigned alt_draw[VP_BIND];
    vt_camera early;
    unsigned sources,slot[2],confirmed,mrt,motion_pass,gpu_count;
    uint64_t gpu_vs[VP_BIND];
    const char *reason;
    unsigned has_stencil, anchor_pass;
    uint64_t guest_size[VP_BIND], bound_size[VP_BIND];
    unsigned mask[VP_BIND], draw[VP_BIND], elem[VP_BIND], seen[VP_BIND], rotated[VP_BIND];
    unsigned region[VP_BIND], source[VP_BIND], fmt, reverse, origin, flip_y, bad, absent, unmapped, pending, over, pass;
    float depth[TD_POINTS][TD_PATCH*TD_PATCH];
} td_snapshot;
static td_snapshot td_queue[TD_COUNT], td_tmp;
static vka_span td_memory;
static _Atomic unsigned char td_ready[TD_COUNT];
static unsigned td_used, td_sent, td_sealed;
static void td_publish(void);
static td_window tdw;
#ifdef __ANDROID__
// Latched before publishing the first snapshot. No callback sees a mode change.
static int td_sgsr;
static vka_tdk_uploads td_uploads;
#endif
static struct {
    td_pass target, best, pass;
    unsigned module[VKA_NSTAGE], matching, same_image, prior, score, passes, draws, selected, matched, sent, cs;
    unsigned tries, unbound, descriptor, zero_buffer, short_range, alignment, overflow, exhausted;
    unsigned unsupported, narrow, storage, invalid, depth_count, cap, geometry, indexed, repeated, indirect;
    unsigned limited, missing, dropped, changes, graph, targets, hud;
    uint64_t start, last_fs, last_dst;
    unsigned last_state;
    unsigned hud_first,hud_last,hud_hits,hud_after,hud_passes,hud_lost,pass_start,base,level;
    uint64_t hud_fs,serial;
    unsigned generation;
    uint64_t keys[1024];
    int eligible;
} td;

#include "vka_tdk_modules.inc"
#include "vka_tdk_color.inc"
#include "vka_tdk_motion.inc"
#include "vka_tdk_graph.inc"
static void td_finish(void) {
    // Last copy may belong to an earlier submit or to a still-open command buffer.
    // Never expose the mutable frame to a completion callback.
    td_sealed=td_used;
    td_publish();
    const char *state=tdw.step==0?"discovery":td.sent?"recorded":td.cap?"allocation":
        !td.depth_count?"no_depth":!td.score?"no_profile":!td.matched?"profile_changed":
        td.storage?"storage_write":td.narrow?"viewport":td.invalid?"no_ubo":"unsupported";
    // Between consecutive replay ticks, including prepare at the next boundary.
    // The discovery interval stays separate from the 64 measured intervals.
    char uploads[224]="";
#ifdef __ANDROID__
    vka_tdk_upload_probe=NULL;
    snprintf(uploads,sizeof uploads," gw_calls=%llu gw_wide=%llu gw_tiny=%llu gw_both=%llu gw_bytes=%llu gw_ns=%llu",
        td_uploads.calls,td_uploads.wide,td_uploads.tiny,td_uploads.both,td_uploads.bytes,td_uploads.ns);
#endif
    TDLOG("frame","step=%u status=%s passes=%u depth=%u excluded=%u matches=%u rect_reject=%u storage=%u invalid=%u draws=%u indexed=%u duplicate=%u indirect=%u overflow=%u cs=%u hud_like=%u hud_lost=%u graph=%u unresolved=%u limited=%u dropped=%u elapsed_ns=%llu%s",
        tdw.step,state,td.passes,td.depth_count,td.unsupported,td.matched,td.narrow,td.storage,td.invalid,
        td.draws,td.indexed,td.repeated,td.indirect,td.geometry,td.cs,td.hud,td.hud_lost,td.graph,td.missing,td.limited,td.dropped,td_time()-td.start,uploads);
    if (tdw.step && td.matched)
        TDLOG("acquisition","attempts=%u unbound=%u no_descriptor=%u zero_buffer=%u short_range=%u alignment=%u overflow=%u exhausted=%u",
            td.tries,td.unbound,td.descriptor,td.zero_buffer,td.short_range,td.alignment,td.overflow,td.exhausted);
    if (!tdw.step || (!td.sent && td.best.draws)) {
        td.target=td.best; td.score=td_score(td.target);
        TDLOG("profile","w=%u h=%u vk=%u colors=%u vs=%016llx writes=%u score=%u",td.target.w,td.target.h,td.target.fmt,
            td.target.colors,(unsigned long long)td.target.shader,td.target.draws,td.score);
    }
}
static int td_tick(void) {
    uint64_t f=vka_temporal_frame();
    if (tdw.seen && tdw.frame==f) return td_active;
    if (td_active) td_finish();
    unsigned request=(unsigned)VKA_ENV("DM_VK_TDK",0);
#ifdef __ANDROID__
    if (!tdw.phase && td_phase(request)>0 && td_phase(request)<=TD_PHASES)
        td_sgsr=request<=TD_PHASES;
#endif
    td_active=td_next(&tdw,f,td_phase(request));
    if (!td_active) return 0;
#ifdef __ANDROID__
    td_uploads=(vka_tdk_uploads){0};
    vka_tdk_upload_probe=&td_uploads;
#endif
    td_pass profile=td.target;
    memset(&td,0,sizeof td);
    td.graph=tdw.step==6 || tdw.step==32 || tdw.step==58;
    tc_frame();
    td.start=td_time();
    if (!tdw.step) {
#ifdef __ANDROID__
        const int sgsr=td_sgsr;
#else
        const int sgsr=0;
#endif
        TDLOG("begin","schema=8 slots=%u bytes=%u api=%u driver=%u vendor=%u device=%u sgsr=%d",TD_FRAMES,TD_SIZE*TD_COUNT,
            V.props.apiVersion,V.props.driverVersion,V.props.vendorID,V.props.deviceID,sgsr);
    } else { td.target=profile; td.score=td_score(profile); }
    return 1;
}
static void td_begin(vka_img *const images[9],const uint32_t levels[9],const uint32_t bases[9]) {
    if (!td_tick()) return;
    td.passes++; td_zwrite=0; td.last_fs=0; td.changes=0; td.eligible=td.same_image=td.matching=td.selected=td.prior=0;
    td.pass=(td_pass){0};
    td.hud_hits=td.hud_after=0;
    td.pass_start=td.draws;
    td.serial=images[0]?images[0]->serial:0;
    td.generation=images[0]?images[0]->pose_generation:0;
    td.level=levels[0]; td.base=bases[0];
    if (td.graph && td.passes>128) td.dropped++;
    if (td.graph && td.passes<=128) {
        char out[680]=""; size_t used=0;
        for (unsigned i=0;i<9 && used<sizeof out;i++) if (images[i]) {
            const vka_img *a=images[i];
            used+=(size_t)snprintf(out+used,sizeof out-used," %c%u=%llu/%u/%u/%ux%u/%u/%u/%u",
                i==8?'D':'C',i==8?0:i,(unsigned long long)a->serial,a->pose_generation,(unsigned)(i==8?R.df:R.cf[i]),
                a->w,a->h,levels[i],bases[i],i==8?R.dnl:R.cnl[i]);
        }
        TDLOG("pass","p=%u area=%ux%u%s",td.passes,R.area.extent.width,R.area.extent.height,out);
    }
    tc_begin(images,levels,bases);
    const vka_img *z=images[8];
    if (!R.df || !z) return;
    td.depth_count++;
    if (td.sent) {
        td_snapshot *s=&td_queue[td_used-1];
        td.same_image=s->job.depth==z->img;
        if (td.same_image && (s->job.v.serial!=z->serial || s->job.v.generation!=z->pose_generation))
            s->discontinuity=1;
    }
    if (!z->img || !z->pose_generation || z->samples!=1 || z->depth!=1 || z->base || z->lvk ||
        z->vbind || z->gl_ahb || z->par || z->rs || !(z->usage&VK_IMAGE_USAGE_TRANSFER_SRC_BIT) ||
        !(z->aspect&VK_IMAGE_ASPECT_DEPTH_BIT) || levels[8] || bases[8]>=z->layers || R.dnl!=1 ||
        (z->cflags&(VK_IMAGE_CREATE_SPARSE_BINDING_BIT|VK_IMAGE_CREATE_PROTECTED_BIT)) ||
        (z->f.vk!=VK_FORMAT_D16_UNORM && z->f.vk!=VK_FORMAT_D24_UNORM_S8_UINT &&
         z->f.vk!=VK_FORMAT_D32_SFLOAT && z->f.vk!=VK_FORMAT_D32_SFLOAT_S8_UINT)) {
        if (++td.unsupported<=3 && (!tdw.step || td.graph))
            TDLOG("exclude","p=%u vk=%u samples=%u usage=%u level=%u layers=%u sparse=%u generation=%u",
                td.passes,(unsigned)z->f.vk,z->samples,(unsigned)z->usage,levels[8],R.dnl,!!z->rs,z->pose_generation);
        return;
    }
    // Never treat guest viewport coordinates as physically scaled ones.
    if (z->w!=z->d.width || z->h!=z->d.height || R.area.offset.x || R.area.offset.y) { td.narrow++; return; }
    unsigned colors=0;
    for (unsigned i=0;i<R.ncolor;i++) colors+=!!R.catt[i];
    td.pass=(td_pass){z->w,z->h,z->f.vk,colors,0,0};
    td.eligible=1;
    if (!tdw.step) return;
    if (td.sent) {
        td_snapshot *s=&td_queue[td_used-1];
        // Continue ONLY on this frame's exact depth view. A later pass may use
        // a different shader and MRT count but must preserve the viewport.
        if (s->discontinuity || s->job.depth!=z->img || s->job.v.serial!=z->serial ||
            s->job.v.generation!=z->pose_generation || s->job.v.layer!=bases[8] ||
            s->fmt!=(unsigned)z->f.vk || s->job.v.w>R.area.extent.width ||
            s->job.v.h>R.area.extent.height || (int)s->origin!=vka_origin_ll()) return;
        memcpy(&td_tmp,s,offsetof(td_snapshot,depth));
        td.matching=1; td.prior=s->job.n;
        return;
    }
    // Depth pixels are populated on completion, not on the recording thread.
    memset(&td_tmp,0,offsetof(td_snapshot,depth));
    td_tmp.pass=td.passes; td_tmp.fmt=z->f.vk;
    td_tmp.job.depth=z->img;
    td_tmp.has_stencil=!!(z->aspect&VK_IMAGE_ASPECT_STENCIL_BIT);
    td_tmp.job.v=(vt_view){tdw.frame,z->serial,z->pose_generation,tdw.phase,bases[8],0,0};
}
static uint64_t td_hash(const void *ptr,unsigned bytes) {
    const uint8_t *p=ptr; uint64_t h=1469598103934665603ull;
    for (unsigned j=0;j<bytes;j++) h=(h^p[j])*1099511628211ull;
    return h;
}
// Local labels for reused physical subranges. Never export Vulkan handles
// or guest addresses. Equal labels do not guarantee equal allocation lifetime.
static unsigned td_region(VkBuffer buffer,VkDeviceSize offset) {
    static struct { VkBuffer buffer; VkDeviceSize offset; } seen[1024];
    static unsigned used;
    for (unsigned i=0;i<used;i++) if (seen[i].buffer==buffer && seen[i].offset==offset) return i+1;
    if (used>=1024) return 0;
    seen[used].buffer=buffer; seen[used].offset=offset;
    return ++used;
}
static void td_uniforms(const vka_dstate *d,uint64_t vs) {
    vp_job *p=&td_tmp.job;
    for (int i=0;i<g_wk.n[0];i++) {
        const vka_res *r=&g_wk.r[0][i];
        if (r->what!=VKA_R_BUF || r->desc!=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) continue;
        td.tries++;
        if (!r->addr) { td.unbound++; td_tmp.absent++; continue; }
        unsigned k=0;
        while (k<p->n && (p->ranges[k].shader!=vs || p->ranges[k].bind!=r->binding || td_tmp.elem[k]!=r->elem)) k++;
        if (k==p->n && p->n>=VP_BIND) { td.exhausted++; td_tmp.over++; continue; }
        const VkDescriptorBufferInfo *bi=NULL;
        for (unsigned a=0;a<g_w.n;a++) {
            const VkWriteDescriptorSet *u=&g_w.w[a];
            if (u->descriptorType==VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER && g_w.ad[a]==r->addr &&
                u->dstBinding==r->binding && u->dstArrayElement==r->elem) { bi=u->pBufferInfo; break; }
        }
        if (!bi || !bi->buffer) { td.descriptor++; td_tmp.absent++; continue; }
        if (bi->buffer==g_zero.buf) { td.zero_buffer++; td_tmp.absent++; continue; }
        if (k<p->n) {
            td_tmp.seen[k]++;
            if (p->ranges[k].src!=bi->buffer || p->ranges[k].off!=bi->offset ||
                td_tmp.bound_size[k]!=bi->range) {
                td_tmp.rotated[k]++;
                unsigned bytes=p->ranges[k].bytes;
                if (k>=td.prior && !td_tmp.alternate[k].src &&
                        (bi->buffer!=p->ranges[k].src || bi->offset!=p->ranges[k].off) &&
                        (!r->size || r->size>=bytes) && bi->range!=VK_WHOLE_SIZE && bi->range>=bytes &&
                        !(bi->offset%4) && bi->offset<=UINT64_MAX-bytes) {
                    td_tmp.alternate[k]=(vp_range){bi->buffer,bi->offset,vs,r->binding,bytes};
                    td_tmp.alt_draw[k]=td.draws;
                }
            }
            continue;
        }
        if ((r->size && r->size<64) || bi->range<64 || bi->range==VK_WHOLE_SIZE) { td.short_range++; td_tmp.bad++; continue; }
        if (bi->offset%4) { td.alignment++; td_tmp.bad++; continue; }
        unsigned bytes=bi->range<TD_PREFIX?(unsigned)bi->range&~3u:TD_PREFIX;
        if (r->size && r->size<bytes) bytes=(unsigned)r->size&~3u;
        if (bi->offset>UINT64_MAX-bytes || r->addr>UINT64_MAX-bytes) { td.overflow++; td_tmp.bad++; continue; }
        unsigned j=p->n++;
        p->ranges[j]=(vp_range){bi->buffer,bi->offset,vs,r->binding,bytes};
        td_tmp.at_pass[j]=td.passes; td_tmp.seen[j]=1; td_tmp.draw[j]=td.draws; td_tmp.elem[j]=r->elem;
        td_tmp.guest_size[j]=r->size; td_tmp.bound_size[j]=bi->range;
        for (unsigned u=0;u<16;u++) if (d->b.ubo[0][u].addr==r->addr &&
                d->b.ubo[0][u].size==r->size) td_tmp.mask[j]|=1u<<u;
        td_tmp.region[j]=td_region(bi->buffer,bi->offset);
        uint8_t cpu[TD_PREFIX];
        if (!vka_tex_gw_overlay(r->addr,bytes,NULL)) { td_tmp.pending++; td_tmp.source[j]=1; }
        else if (!cpu_read(r->addr,cpu,bytes)) { td_tmp.unmapped++; td_tmp.source[j]=2; }
        else if (!vka_tex_gw_overlay(r->addr,bytes,cpu)) { td_tmp.pending++; td_tmp.source[j]=1; }
        else {
            if (UB.q.n) ub_apply(r->addr,cpu,bytes);
            td_tmp.hash[j]=td_hash(cpu,bytes);
            tv_candidate(&td_tmp,cpu,j);
        }
    }
}
static void td_draw(const vka_dstate *d,vka_shader *const sh[VKA_NSTAGE],const p_draw *dw,const p_draw_idx *di) {
    if (!R.on || d->rast_discard || !sh[0]) return;
    uint64_t vs=sh[0]->key,fs=sh[1]?sh[1]->key:0;
    td.draws++;
    int count=dw?dw->count:di->count, indirect=!!(dw?dw->ind:di->ind);
    if (sh[1] && !d->ds.dt && R.area.extent.width>=640 && count<=6)
        tm_observe(sh[1],1);
    int test=R.df && d->ds.dt, write=test && d->ds.dw, blend=d->color.blend_en&1;
#ifdef __ANDROID__
    if (td_sgsr) ts_draw(sh[1] && !test && !write && !blend && !indirect && (count==3 || count==6));
#endif
    if (td.graph && td.passes<=128 && td.changes<5 && sh[1] &&
        (!td.changes || td.last_fs!=fs || td.last_state!=(unsigned)(blend+test*2+write*4))) {
        td.last_fs=fs; td.last_state=blend+test*2+write*4; td.changes++;
        TDLOG("draw","p=%u change=%u vs=%016llx fs=%016llx blend=%d test=%d write=%d count=%d indirect=%d",
            td.passes,td.changes,(unsigned long long)vs,(unsigned long long)fs,blend,test,write,count,indirect);
        td_edges(1,fs);
    } else if (td.graph && sh[1] && td.changes>=5 &&
        (td.last_fs!=fs || td.last_state!=(unsigned)(blend+test*2+write*4))) td.dropped++;
    // Track the full pass independently of the short resource graph budget.
    if (blend && !test && !write) {
        td.hud++;
        if (!td.hud_hits++) { td.hud_first=td.draws; td.hud_fs=fs; }
        td.hud_last=td.draws;
    } else if (td.hud_hits) td.hud_after++;
    if (!td.eligible || !write || !vs) return;
    if (indirect) td.indirect++;
    if (di && !indirect && di->instances==1 && di->ibuf && count>=3) {
        td.indexed++;
        uint64_t key[]={vs,fs,di->ibuf,di->itype,di->base_vertex,di->base_instance,count,d->vbuf[0].address};
        uint64_t h=td_hash(key,sizeof key)|1;
        unsigned j=0;
        for (;j<16;j++) {
            uint64_t *a=&td.keys[(h+j)&1023];
            if (!*a || *a==h) { td.repeated+=*a!=0; *a=h; break; }
        }
        td.geometry+=j==16;
    }
    unsigned df=d->ds.df;
    int reverse=df==NVN_DEPTH_FUNC_GEQUAL || df==NVN_DEPTH_FUNC_GREATER;
    if (td.matching && df==NVN_DEPTH_FUNC_EQUAL) reverse=td_tmp.reverse;
    else if (!reverse && df!=NVN_DEPTH_FUNC_LEQUAL && df!=NVN_DEPTH_FUNC_LESS) return;
    if (!d->has_vp || d->vp[0][0]!=0 || d->vp[0][1]!=0 || d->dr[0]!=0 || d->dr[1]!=1) { td.narrow++; return; }
    float w=d->vp[0][2],h=d->vp[0][3];
    if (!(w>=128 && h>=72 && w<=R.area.extent.width && h<=R.area.extent.height) || (unsigned)w!=w || (unsigned)h!=h) {
        td.narrow++; return;
    }
    // Same viewport convention as vka_draw.c, including the NVN Y swizzle.
    uint32_t sw; memcpy(&sw,d->vp_sw[0],sizeof sw);
    unsigned flip_y=!vka_origin_ll() ^ (sw==0x100);
    if (sw && sw!=0x100) {
        if (td.matching) td_queue[td_used-1].discontinuity=1;
        if (td.matching || !td.sent) td_tmp.job.mismatch=1;
        td.narrow++; return;
    }
    // The pass keeps its first shader as its identity for the next profile.
    // A sparse scene can sort another object first in some frames, so a
    // measured frame takes the profile's pass at its first draw with the
    // profile's shader, within the first TD_SEEK depth writes.
    int first=!td.pass.draws++;
    if (first) td.pass.shader=vs;
    if (first && td.matching) {
        td.selected=1; td.matched++;
    } else if (!td.selected && !td.matching && tdw.step && !td.sent && td.pass.draws<=TD_SEEK &&
               td_like(td.target,(td_pass){td.pass.w,td.pass.h,td.pass.fmt,td.pass.colors,0,vs})) {
        td.selected=1; td.matched++; td_tmp.reverse=reverse; td_tmp.origin=vka_origin_ll(); td_tmp.flip_y=flip_y;
        td_tmp.job.v.w=(unsigned)w; td_tmp.job.v.h=(unsigned)h;
    }
    if (!td.selected) return;
    if (td_tmp.flip_y!=flip_y) {
        if (td.matching) td_queue[td_used-1].discontinuity=1;
        td_tmp.job.mismatch=1; return;
    }
    if (td_tmp.job.v.w!=w || td_tmp.job.v.h!=h || (int)td_tmp.reverse!=reverse) { td_tmp.job.mismatch=1; return; }
    tm_observe(sh[0],0);
    if (td.pass.draws<=96) td_uniforms(d,vs);
}
static void td_cs(const vka_shader *s) {
    if (!s || !td_tick()) return;
    td.cs++;
    if (!td.module[5]) for (int i=0;i<g_wk.n[5];i++) {
        const vka_res *r=&g_wk.r[5][i];
        if (r->what==VKA_R_IMG && (r->flags&DMSH_VK_BF_RW)) { tm_observe(s,5); break; }
    }
    if (!td.graph) return;
    if (td.cs>384) { td.dropped++; return; }
    td_edges(5,s->key);
}

static void td_end(void) {
    if (td.hud_hits && tdw.step) {
        if (td.hud_passes++<32)
            TDLOG("hud","p=%u first=%u last=%u start=%u end=%u hits=%u other_after=%u fs=%016llx serial=%llu gen=%u mip=%u layer=%u layers=%u area=%ux%u discard=%u",
                td.passes,td.hud_first,td.hud_last,td.pass_start+1,td.draws,td.hud_hits,td.hud_after,
                (unsigned long long)td.hud_fs,(unsigned long long)td.serial,td.generation,td.level,td.base,R.cnl[0],
                R.area.extent.width,R.area.extent.height,(unsigned)R.c_dc&1);
        else td.hud_lost+=td.hud_hits;
    }
    if (td.graph && td.passes<=128)
        TDLOG("close","p=%u discard=%u depth_update=%u storage=%u zwrite=%u",td.passes,(unsigned)R.c_dc,!!R.dwrote,!!R.swrite,!!td_zwrite);
#ifdef __ANDROID__
    if (td_sgsr) ts_end();
#endif
    tc_end();
    if (td.same_image && !td.matching && td_zwrite)
        td_queue[td_used-1].discontinuity=1;
    if (!td.eligible) return;
    if (td.matching && td_zwrite) {
        td_queue[td_used-1].last_write=td.passes;
        td_tmp.last_write=td.passes;
    }
    if (R.swrite) { td.storage++; return; }
    if (td.pass.draws && R.dwrote && td_score(td.pass)>td_score(td.best)) td.best=td.pass;
    if (!td.matching && (!td.selected || !R.dwrote)) return;
    vp_job *p=&td_tmp.job;
    if (p->mismatch) { td.narrow++; return; }
    if (!p->n) { td.invalid++; return; }
    if ((!td.sent && td_used>=TD_COUNT) || (!td_memory.buf && !vka_static(TD_SIZE*TD_COUNT,16,&td_memory))) {
        td.cap++; return;
    }
    if (!td.sent) {
        td_tmp.first=td_tmp.last_write=td.passes;
        td_used++;
    }
    unsigned idx=td_used-1;
    VkDeviceSize base=td_memory.off+idx*TD_SIZE;
    p->data=td_memory.ptr+idx*TD_SIZE;
    // Two frame-private planes alternate on the ordered GPU queue. Both
    // barriers are mandatory. No CPU reader runs until the frame is sealed.
    if (td.matching && td_zwrite && td.pass.draws && td.pass.colors>=2) td_tmp.mrt=1;
    int take_z=!td.sent || (td.matching && !td_zwrite &&
        td_tmp.last_write>td_tmp.pass);
    int work=take_z || td.prior<p->n;
    if (work) vka_barrier(g_cb);
    for (unsigned j=td.prior;j<p->n;j++) {
        vp_range *r=&p->ranges[j];
        VkBufferCopy copy={r->off,base+j*TD_PREFIX,r->bytes};
        vk.vkCmdCopyBuffer(g_cb,r->src,td_memory.buf,1,&copy);
        const vp_range *alt=&td_tmp.alternate[j];
        if (alt->src) {
            VkBufferCopy second={alt->off,base+TD_PRIMARY+j*TD_PREFIX,alt->bytes};
            vk.vkCmdCopyBuffer(g_cb,alt->src,td_memory.buf,1,&second);
        }
    }
    if (take_z) {
        // Keep the exact copy paired with tv_record, even if later passes
        // wrap the late probe ring. Never retain a pointer to the dense scratch.
        td_tmp.depth_off=TD_UB+(td_tmp.planes++%TD_PLANES)*TD_PLANE;
        if (td_tmp.mrt && !td_tmp.motion_pass) {
            td_tmp.anchor_pass=td.passes;
            td_tmp.depth_off=TD_ANCHOR;
        }
        td_tmp.depth_submit=0; td_tmp.pass=td.passes;
        p->stencil=td_tmp.has_stencil && !!R.sf;
    }
    for (unsigned st=0;take_z && st<=p->stencil;st++) {
        VkBufferImageCopy copies[TD_POINTS];
        int radius=st?0:4;
        for (unsigned j=0;j<TD_POINTS;j++) {
            copies[j]=(VkBufferImageCopy){
                .bufferOffset=base+td_tmp.depth_off+(st?TD_STENCIL+4*j:TD_Z*j),
                .imageSubresource={st?VK_IMAGE_ASPECT_STENCIL_BIT:VK_IMAGE_ASPECT_DEPTH_BIT,0,p->v.layer,1},
                .imageOffset={(int32_t)((2*(j%9)+1)*p->v.w/18)-radius,(int32_t)((2*(j/9)+1)*p->v.h/10)-radius,0},
                .imageExtent={st?1:TD_PATCH,st?1:TD_PATCH,1}};
        }
        vk.vkCmdCopyImageToBuffer(g_cb,p->depth,VK_IMAGE_LAYOUT_GENERAL,td_memory.buf,TD_POINTS,copies);
    }
    if (take_z && td_tmp.mrt && !td_tmp.motion_pass) tv_record(&td_tmp,idx);
    if (work) {
        vka_barrier(g_cb);
        td_tmp.touched=1;
    }
    memcpy(&td_queue[idx],&td_tmp,offsetof(td_snapshot,depth));
    td.sent=1;
}
static void td_compare(const td_snapshot *a,const td_snapshot *b) {
    const vp_job *x=&a->job,*y=&b->job;
    if (x->v.shot!=y->v.shot) return;
    unsigned common=0;
    for (unsigned i=0;i<x->voters;i++) for (unsigned j=0;j<y->voters;j++) common+=x->votes[i]==y->votes[j];
#if !defined(__ANDROID__) && !defined(TD_TEST_MOTION)
    tv_report(a,b,common,&(tv_result){.reason="mock"});
#endif
    float tr[16]={0};
    const char *gate=x->v.frame+1!=y->v.frame?"gap":a->discontinuity || b->discontinuity || !vt_same_view(&x->v,&y->v) || a->fmt!=b->fmt ||
        a->reverse!=b->reverse || a->origin!=b->origin || a->flip_y!=b->flip_y?"view":!x->valid || !y->valid?"matrix":
        common<2?"sources":a->pass<a->last_write || b->pass<b->last_write?"stale_depth":!vt_reproject(&y->camera,&x->camera,tr)?"inverse":"ok";
    vt_raster_matrix(tr,b->flip_y);
    char grid[TD_POINTS+1]; memset(grid,'x',TD_POINTS); grid[TD_POINTS]=0;
    unsigned n=0,counts[5]={0}; float mag=0,dx=0,dy=0,err=0;
    if (!strcmp(gate,"ok")) for (unsigned j=0;j<TD_POINTS;j++) {
        float u=(2*(j%9)+1)*y->v.w/18+.5f,v=(2*(j/9)+1)*y->v.h/10+.5f;
        float z=b->depth[j][40],mv[2],pz;
        if ((!b->reverse && z>=1) || !vt_motion(tr,u,v,z,y->v.w,y->v.h,mv,&pz)) continue;
        dx+=mv[0]; dy+=mv[1]; mag+=hypotf(mv[0],mv[1]); n++;
        float e=0;
        unsigned why=td_check(a->depth[j],mv[0],mv[1],pz,&e);
        grid[j]="oueam"[why];
        counts[why]++; err+=e;
    }
    unsigned checked=counts[TD_AGREE]+counts[TD_MISMATCH];
    VLOG("tdk: pair ns=%llu tid=%d phase=%u f=%llu prev=%llu gate=%s common=%u projected=%u outside=%u undefined=%u edge=%u agree=%u mismatch=%u mean_abs_z=%.8g mean_px=%.6g,%.6g length_px=%.6g grid=%s",
        td_time(),(int)gettid(),y->v.shot,(unsigned long long)y->v.frame,(unsigned long long)x->v.frame,gate,common,n,
        counts[0],counts[1],counts[2],counts[3],counts[4],checked?err/checked:0,n?dx/n:0,n?dy/n:0,n?mag/n:0,grid);
}
static void td_depth_span(const td_snapshot *s) {
    const vp_job *p=&s->job;
    const char *gate=s->discontinuity?"view":
        s->fmt!=VK_FORMAT_D24_UNORM_S8_UINT || !s->reverse?"unsupported":
        !s->anchor_pass || s->anchor_pass!=s->motion_pass?"missing":
        s->last_write>=s->pass?"stale":
        s->depth_off==TD_ANCHOR || s->last_write<=s->anchor_pass?"single":"ok";
    unsigned count[TD_CLASSES]={0};
    char grid[TD_POINTS+1]="", centers[TD_POINTS*12+1]="";
    if (!strcmp(gate,"ok")) {
        for (unsigned i=0;i<TD_POINTS*TD_PATCH*TD_PATCH;i++) {
            uint32_t a,b;
            memcpy(&a,p->data+TD_ANCHOR+4*i,4);
            memcpy(&b,p->data+s->depth_off+4*i,4);
            unsigned k=td_zclass(a,b);
            count[k]++;
            if (i%(TD_PATCH*TD_PATCH)==TD_PATCH*TD_PATCH/2) {
                unsigned j=i/(TD_PATCH*TD_PATCH);
                grid[j]="cagesnf"[k];
                snprintf(centers+12*j,13,"%06x%06x",a&0xffffffu,b&0xffffffu);
            }
        }
    }
    VLOG("tdk: depth_span ns=%llu tid=%d phase=%u f=%llu gate=%s early=%u last_write=%u late=%u clear=%u appeared=%u gone=%u equal=%u small=%u nearer=%u farther=%u centers=%s d24=%s",
        td_time(),(int)gettid(),p->v.shot,(unsigned long long)p->v.frame,gate,s->anchor_pass,
        s->last_write,s->pass,count[TD_CLEAR],count[TD_APPEARED],count[TD_GONE],count[TD_EQUAL],
        count[TD_SMALL],count[TD_NEARER],count[TD_FARTHER],grid[0]?grid:"none",centers[0]?centers:"none");
}

static void td_complete(void *arg) {
    td_snapshot *s=arg;
    vp_job *p=&s->job;
    td_depth_span(s);
    vp_vote_stride(p,TD_PREFIX,s->reverse);
    s->confirmed=s->sources==2 && p->valid && tv_same(&s->early,&p->camera);
    unsigned mismatch=0;
    for (unsigned i=0;i<p->n;i++) {
        vp_range *r=&p->ranges[i];
        const char *status=s->source[i]==1?"gpu_pending":s->source[i]==2?"cpu_unmapped":
            td_hash(p->data+i*TD_PREFIX,r->bytes)==s->hash[i]?"equal":"different";
        mismatch+=status[0]=='d';
        if ((i==s->slot[0] || i==s->slot[1]) && strcmp(status,"equal")) s->confirmed=0;
        int offset=-1, transposed=-1, projection=-1, first_offset=-1, first_t=-1;
        unsigned candidates=0,projections=0; int proj_t=-1;
        float cx=0,cy=0,first_x=0,first_y=0;
        for (unsigned a=0;a+64<=r->bytes;a+=16) {
            float m[16]; memcpy(m,p->data+i*TD_PREFIX+a,64);
            for (int t=0;t<2;t++) {
                vt_camera c;
                if (!vt_decode(m,t,(float)p->v.w/p->v.h,&c)) continue;
                if (c.projection) {
                    projections++;
                    if (projection<0) {
                        proj_t=t;
                        projection=(int)a;
                        cx=c.center[0]*p->v.w*.5f; cy=c.center[1]*p->v.h*.5f;
                    }
                    continue;
                }
                if (!candidates) {
                    first_offset=(int)a; first_t=t;
                    first_x=c.center[0]*p->v.w*.5f; first_y=c.center[1]*p->v.h*.5f;
                }
                candidates++;
                if (!p->valid || offset>=0) continue;
                unsigned k=0;
                while (k<16 && fabsf(c.m[k]-p->camera.m[k])<=1e-6f) k++;
                if (k==16) { offset=(int)a; transposed=t; }
            }
        }
        // Only descriptor copies recorded by the time of the Z anchor can
        // support that anchor. Count independent VS keys, never bindings.
        if (offset>=0 && candidates==1 && r->shader && s->at_pass[i] &&
            s->at_pass[i]<=s->motion_pass && s->submission[i] && s->submission[i]<=s->depth_submit) {
            unsigned k=0;
            while (k<s->gpu_count && s->gpu_vs[k]!=r->shader) k++;
            if (k==s->gpu_count) s->gpu_vs[s->gpu_count++]=r->shader;
        }
        const char *second="none";
        if (s->alternate[i].src) {
            const uint8_t *alt=p->data+TD_PRIMARY+i*TD_PREFIX;
            second=!memcmp(alt,p->data+i*TD_PREFIX,r->bytes)?"equal":"different";
            if (offset>=0) {
                float m[16]; vt_camera c;
                memcpy(m,alt+offset,sizeof m);
                second=!vt_decode(m,transposed,(float)p->v.w/p->v.h,&c)?"undecodable":
                    tv_same(&c,&p->camera)?"same_vp":"other_vp";
            }
        }
        VLOG("tdk: ubo ns=%llu tid=%d phase=%u f=%llu slot=%u vs=%016llx bind=%u bytes=%u source=%s gpu=done region=%u submit=%llu pass=%u draw=%u elem=%u mask=%u guest=%llu bound=%llu seen=%u rotated=%u candidates=%u first_offset=%d first_t=%d first_px=%.7g,%.7g vp_offset=%d transpose=%d proj_offset=%d proj_px=%.7g,%.7g projections=%u proj_t=%d second=%s second_draw=%u",
            td_time(),(int)gettid(),p->v.shot,(unsigned long long)p->v.frame,i,(unsigned long long)r->shader,r->bind,r->bytes,status,
            s->region[i],(unsigned long long)s->submission[i],s->at_pass[i],s->draw[i],s->elem[i],s->mask[i],
            (unsigned long long)s->guest_size[i],(unsigned long long)s->bound_size[i],s->seen[i],s->rotated[i],candidates,first_offset,first_t,first_x,first_y,offset,transposed,projection,cx,cy,projections,proj_t,second,s->alt_draw[i]);
    }
    memset(p->data,0,TD_UB);
    unsigned bins[256]={0},labels=0,nonzero=0,zcount=0;
    VkFormat fmt=s->fmt==VK_FORMAT_D32_SFLOAT_S8_UINT?VK_FORMAT_D32_SFLOAT:(VkFormat)s->fmt;
    for (unsigned i=0;i<TD_POINTS;i++) {
        const uint8_t *base=p->data+s->depth_off+i*TD_Z;
        for (unsigned j=0;j<TD_PATCH*TD_PATCH;j++) {
            float z=vt_value(fmt,base+j*(fmt==VK_FORMAT_D16_UNORM?2:4),0);
            s->depth[i][j]=(!s->reverse && z>=1)?0:z;
        }
        zcount+=s->depth[i][40]>0 && s->depth[i][40]<=1;
        if (p->stencil) {
            unsigned b=p->data[s->depth_off+TD_STENCIL+4*i];
            labels+=bins[b]++==0; nonzero+=b!=0;
        }
    }
    char matrix[360]=""; size_t len=0;
    if (p->voters) for (int i=0;i<16 && len<sizeof matrix;i++)
        len+=(size_t)snprintf(matrix+len,sizeof matrix-len,"%s%.9g",i?",":p->valid?" vp=":" provisional=",p->camera.m[i]);
    VLOG("tdk: pose ns=%llu tid=%d phase=%u f=%llu submit=%llu first=%u last_write=%u planes=%u motion_pass=%u early_ok=%u sample_slot=%u gpu_votes=%u motion_status=%s discontinuity=%u zsubmit=%llu p=%u serial=%llu gen=%llu layer=%u vk=%u rect=%ux%u reverse=%u origin_ll=%u flip_y=%u ubos=%u pending=%u unmapped=%u different=%u missing=%u range=%u capped=%u votes=%u consensus=%u zpoints=%u stencil=%u labels=%u nonzero=%u center_px=%.7g,%.7g jitter_applied=0%s",
        td_time(),(int)gettid(),p->v.shot,(unsigned long long)p->v.frame,(unsigned long long)p->fence,s->first,s->last_write,s->planes,s->motion_pass,s->confirmed,(unsigned)(s-td_queue),s->gpu_count,s->reason?s->reason:"no_mrt",s->discontinuity,(unsigned long long)s->depth_submit,s->pass,
        (unsigned long long)p->v.serial,(unsigned long long)p->v.generation,p->v.layer,s->fmt,p->v.w,p->v.h,s->reverse,s->origin,s->flip_y,
        p->n,s->pending,s->unmapped,mismatch,s->absent,s->bad,s->over,p->voters,p->valid,zcount,p->stencil,labels,nonzero,
        p->camera.center[0]*p->v.w*.5f,p->camera.center[1]*p->v.h*.5f,matrix);
    static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&lock);
    unsigned i=(unsigned)(s-td_queue);
    if (i && td_ready[i-1]) td_compare(s-1,s);
    if (i+1<TD_COUNT && td_ready[i+1]) td_compare(s,s+1);
    td_ready[i]=1;
    pthread_mutex_unlock(&lock);
}
static void td_publish(void) {
    while (td_sent<td_sealed && !td_queue[td_sent].touched) {
        td_snapshot *s=&td_queue[td_sent++];
        if (!s->failed) vka_after(s->job.fence,td_complete,s);
        else VLOG("tdk: failed ns=%llu tid=%d phase=%u f=%llu reason=submit",td_time(),(int)gettid(),s->job.v.shot,(unsigned long long)s->job.v.frame);
    }
}
void vka_diagkit_commit(uint64_t fence,int submitted) {
    tm_commit(fence,submitted);
#if defined(__ANDROID__) || defined(TD_TEST_MOTION)
    tv_commit(fence,submitted);
#endif
    while (tc_sent<tc_used) {
        tc_sample *v=&tc_jobs[tc_sent++]; v->fence=fence;
        if (submitted) vka_after(fence,tc_done,v);
    }
    for (unsigned i=td_sent;i<td_used;i++) {
        td_snapshot *s=&td_queue[i];
        if (!s->touched) continue;
        s->touched=0; s->job.fence=fence;
        if (!submitted) s->failed=1;
        if (!s->depth_submit) s->depth_submit=fence;
        for (unsigned j=0;j<s->job.n;j++) if (!s->submission[j]) s->submission[j]=fence;
    }
    td_publish();
}
#undef TDLOG
