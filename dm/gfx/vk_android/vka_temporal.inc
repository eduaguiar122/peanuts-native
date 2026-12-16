// Selective-mode diagnostics on the replay thread. Keep data local, never dump raw UBOs or images.
// vka_after runs only the readback summary on the completion thread, with immutable metadata.
#include "vka_temporal.h"
enum { VT_VIEWS=12, VT_POINTS=45, VT_SHOTS=6, VT_CAM=12, VT_TRACK=32 };
typedef struct {
    uint64_t key;
    unsigned binding, offset, transpose, stage, hits, varying;
    vt_camera c;
} vt_track;
typedef struct {
    uint64_t frame, output, source, last_fs, last_vs;
    unsigned index, draws, hud, hud_lines, changes, probes, failed, count, scene_passes, cs;
    unsigned taps, pose_draws, output_passes, bad_range, unmapped, pending;
    vt_track cam[VT_CAM];
} vt_state;
static vt_state vt, vt_old;
static uint64_t vt_start;
static unsigned vt_shot;
static _Atomic unsigned vt_presents;
static unsigned vt_pass_draw, vt_pass_ui;
static uint64_t vt_last_fs;
static unsigned vt_last_state;
static void vt_cameras(void) {
    for (unsigned i=0; i<vt.count; i++) {
        const vt_track *t=&vt.cam[i]; const vt_camera *c=&t->c;
        const vt_track *old=NULL;
        if (vt.index && vt_old.frame+1==vt.frame && !t->varying) {
            for (unsigned j=0; j<vt_old.count; j++) {
                const vt_track *q=&vt_old.cam[j];
                if (!q->varying && q->key==t->key && q->binding==t->binding && q->offset==t->offset &&
                    q->transpose==t->transpose && q->stage==t->stage && q->c.projection==c->projection) old=q;
            }
        }
        float x=c->center[0]*720, y=c->center[1]*405;
        float dx=old ? x-old->c.center[0]*720 : 0, dy=old ? y-old->c.center[1]*405 : 0;
        float tr[16];
        int pair=old && vt_reproject(c,&old->c,tr);
        char map[256]=""; size_t used=0;
        if (pair && !c->projection && t->hits>=2 && old->hits>=2)
            for (int k=0;k<16 && used<sizeof map;k++) used+=(size_t)snprintf(map+used,sizeof map-used,"%s%.7g", k ? "," : " prev_clip=", tr[k]);
        VLOG("temporal: camera f=%llu index=%u stage=%u shader=%016llx bind=%u off=%u transpose=%u kind=%s hits=%u varying=%u focal=%.6g,%.6g z=%.6g,%.6g center_px=%.6g,%.6g pair=%d delta_px=%.6g,%.6g%s",
             (unsigned long long)vt.frame,vt.index,t->stage,(unsigned long long)t->key,t->binding,t->offset,t->transpose,
             c->projection ? "P" : "VP_or_MVP",t->hits,t->varying,c->focal[0],c->focal[1],c->a,c->b,x,y,pair,dx,dy,map);
    }
}
static void vt_mesh_frame(void);
static void vt_frame(uint64_t frame) {
    vt_mesh_frame();
    if (vt.index) {
        vt_cameras();
        VLOG("temporal: summary f=%llu index=%u scene_passes=%u draws=%u ubos=%u unreadable=%u bad_range=%u unmapped=%u pending=%u candidates=%u output=%llu hud_like=%u state_changes=%u samples=%u",
            (unsigned long long)vt.frame,vt.index,vt.scene_passes,vt.draws,vt.probes,vt.failed,vt.bad_range,vt.unmapped,vt.pending,vt.count,
            (unsigned long long)vt.output,vt.hud,vt.changes,vt.taps);
        vt_old=vt;
    }
    if (rs_window.left==3 && vt_shot!=rs_window.shots) {
        vt_start=frame; vt_shot=rs_window.shots; vt_old=(vt_state){0};
        atomic_store(&vt_presents,6);
    }
    if (vt_shot && frame>=vt_start && frame-vt_start<VT_TRACK) {
        vt=(vt_state){.frame=frame,.index=(unsigned)(frame-vt_start+1)};
    } else vt.index=0;
}
void vka_temporal_present(uint64_t ticket, uint64_t serial, uint64_t pin) {
    unsigned n=atomic_load(&vt_presents);
    while (n && !atomic_compare_exchange_weak(&vt_presents,&n,n-1)) {}
    if (n) VLOG("temporal: queued ticket=%llu window=%llu pinned=%llu",
                (unsigned long long)ticket,(unsigned long long)serial,(unsigned long long)pin);
}
static void vt_scan(const vka_shader *s, unsigned st) {
    if (!s) return;
    for (int i=0; i<g_wk.n[st] && vt.probes<48; i++) {
        const vka_res *r=&g_wk.r[st][i];
        if (r->what!=VKA_R_BUF || r->desc!=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER || !r->addr || r->size<64) continue;
        float u[1024]; size_t bytes=r->size>sizeof u ? sizeof u : (size_t)r->size;
        vt.probes++;
        // Do not trust stale data under an unfinished opaque GPU write.
        if (r->addr>UINT64_MAX-bytes) { vt.failed++; vt.bad_range++; continue; }
        if (!cpu_read(r->addr,u,bytes)) { vt.failed++; vt.unmapped++; continue; }
        if (!vka_tex_gw_overlay(r->addr,bytes,u)) { vt.failed++; vt.pending++; continue; }
        if (UB.q.n) ub_apply(r->addr,u,bytes);
        for (unsigned at=0; at+16<=bytes/4; at+=4) for (unsigned tr=0;tr<2;tr++) {
            const float *m=u+at;
            float x=m[tr?3:12], y=m[tr?7:13], z=m[tr?11:14];
            if (!vt_finite(x) || !vt_finite(y) || !vt_finite(z) || fabsf(x*x+y*y+z*z-1)>0.004f) continue;
            vt_camera c;
            if (!vt_decode(m,tr,1440.f/810.f,&c)) continue;
            unsigned j=0;
            for (;j<vt.count;j++) {
                vt_track *t=&vt.cam[j];
                if (t->stage!=st || t->key!=s->key || t->binding!=r->binding || t->offset!=4*at || t->transpose!=tr) continue;
                t->hits++; t->varying|=memcmp(t->c.m,c.m,sizeof c.m)!=0;
                break;
            }
            if (j==vt.count && j<VT_CAM) vt.cam[vt.count++]=(vt_track){s->key,r->binding,4*at,tr,st,1,0,c};
        }
    }
}
// Sparse sample of the first stored view per serial/layer. One non-recycled slot per view.
// No staging data or per-texel values leave the process.
typedef struct {
    VkImage image; VkFormat fmt;
    uint64_t serial, frame;
    uint32_t layer, width, height, pass, channel, depth, output_phase;
    uint8_t *ptr;
    VkDeviceSize offset;
} vt_sample;
static vt_sample vt_views[9], vt_queue[VT_SHOTS*VT_VIEWS];
static vka_span vt_stage;
static unsigned vt_used, vt_sent;
static int vt_format(VkFormat fmt) {
    switch (fmt) {
    case VK_FORMAT_R8G8_UNORM: case VK_FORMAT_R8G8_SNORM:
    case VK_FORMAT_R16G16_UNORM: case VK_FORMAT_R16G16_SNORM: case VK_FORMAT_R16G16_SFLOAT:
    case VK_FORMAT_R32G32_SFLOAT: return 2;
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_R16G16B16A16_UNORM: case VK_FORMAT_R16G16B16A16_SFLOAT:
    case VK_FORMAT_R32G32B32A32_SFLOAT: return 4;
    case VK_FORMAT_D32_SFLOAT: case VK_FORMAT_D16_UNORM: case VK_FORMAT_D24_UNORM_S8_UINT: return 1;
    default: return 0;
    }
}
static float vt_value(VkFormat fmt, const uint8_t *p, int ch) {
    uint16_t h; uint32_t v; float f;
    switch (fmt) {
    case VK_FORMAT_R8G8_SNORM: return fmaxf(-1,((int8_t)p[ch])/127.f);
    case VK_FORMAT_R8G8_UNORM: case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB: return p[ch]/255.f;
    case VK_FORMAT_D24_UNORM_S8_UINT: memcpy(&v,p,4); return (v&0xffffff)/16777215.f;
    case VK_FORMAT_R32G32_SFLOAT: case VK_FORMAT_R32G32B32A32_SFLOAT: case VK_FORMAT_D32_SFLOAT:
        memcpy(&f,p+4*ch,4); return f;
    default:
        memcpy(&h,p+2*ch,2);
        if (fmt==VK_FORMAT_R16G16_SNORM) return fmaxf(-1,((int16_t)h)/32767.f);
        if (fmt==VK_FORMAT_R16G16_SFLOAT || fmt==VK_FORMAT_R16G16B16A16_SFLOAT) return vt_half(h);
        return h/65535.f;
    }
}
// Completions can arrive in reverse order within a submission. Compare once, when both
// non-recycled ranges are visible. Report change, never label a changing channel as motion.
static uint8_t vt_ready[VT_SHOTS*VT_VIEWS];
static void vt_compare(const vt_sample *a, const vt_sample *b) {
    int overlay = a->frame==b->frame && a->output_phase && b->output_phase==a->output_phase+1;
    if ((!overlay && (a->frame+1!=b->frame || a->output_phase!=b->output_phase)) || a->serial!=b->serial || a->layer!=b->layer || a->fmt!=b->fmt ||
        a->channel!=b->channel || a->width!=b->width || a->height!=b->height) return;
    int n=vt_format(a->fmt);
    for (int j=0;j<n;j+=2) {
        double x=0,y=0; unsigned count=0,changed=0;
        for (unsigned i=0;i<VT_POINTS;i++) {
            const uint8_t *u=a->ptr+16*i, *v=b->ptr+16*i;
            float dx=vt_value(b->fmt,v,j)-vt_value(a->fmt,u,j);
            float dy=n>1?vt_value(b->fmt,v,j+1)-vt_value(a->fmt,u,j+1):dx;
            if (!vt_finite(dx) || !vt_finite(dy)) continue;
            x+=fabsf(dx); y+=fabsf(dy); count++;
            changed+=fabsf(dx)>0.0001f || fabsf(dy)>0.0001f;
        }
        VLOG("temporal: change f=%llu prev=%llu overlay=%d phase=%u serial=%llu layer=%u slot=%u channels=%s valid=%u changed=%u mad=%.7g,%.7g",
            (unsigned long long)b->frame,(unsigned long long)a->frame,overlay,b->output_phase,(unsigned long long)b->serial,b->layer,b->channel,
            n==1?"Z":j?"BA":"RG",count,changed,count?x/count:0,count?y/count:0);
    }
}
static void vt_report(void *arg) {
    const vt_sample *s=arg; int n=vt_format(s->fmt);
    for (int pair=0;pair<n;pair+=2) {
        float low[2]={0},high[2]={0}; double sum[2]={0};
        unsigned valid=0,zeros=0,mid=0;
        for (int i=0;i<VT_POINTS;i++) {
            const uint8_t *p=s->ptr+16*i;
            float a=vt_value(s->fmt,p,pair), b=n>1?vt_value(s->fmt,p,pair+1):a;
            if (!vt_finite(a)||!vt_finite(b)) continue;
            zeros+=fabsf(a)<0.0001f && fabsf(b)<0.0001f;
            mid+=fabsf(a-.5f)<.0021f && fabsf(b-.5f)<.0021f;
            float x[2]={a,b};
            for (int k=0;k<2;k++) {
                if (!valid || x[k]<low[k]) low[k]=x[k];
                if (!valid || x[k]>high[k]) high[k]=x[k];
                sum[k]+=x[k];
            }
            valid++;
        }
        VLOG("temporal: grid f=%llu p=%u phase=%u slot=%u serial=%llu layer=%u vk=%u size=%ux%u channels=%s valid=%u zero=%u mid=%u min=%.6g,%.6g max=%.6g,%.6g mean=%.6g,%.6g",
            (unsigned long long)s->frame,s->pass,s->output_phase,s->channel,(unsigned long long)s->serial,s->layer,(unsigned)s->fmt,s->width,s->height,
            n==1?"Z":pair?"BA":"RG",valid,zeros,mid,low[0],low[1],high[0],high[1],valid?sum[0]/valid:0,valid?sum[1]/valid:0);
    }
    // Serialize publication and pair generation, including synchronous vka_after callbacks.
    static pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mu);
    for (unsigned i=0;i<VT_SHOTS*VT_VIEWS;i++) if (vt_ready[i]) {
        const vt_sample *q=&vt_queue[i];
        if (q->frame<s->frame || (q->frame==s->frame && q->pass<s->pass)) vt_compare(q,s); else vt_compare(s,q);
    }
    vt_ready[s-vt_queue]=1;
    pthread_mutex_unlock(&mu);
}
#include "vka_pose.inc"
void vka_temporal_commit(uint64_t fence, int submitted) {
    if (!submitted) { vt_sent=vt_used; vp_sent=vp_n; return; }
    while (vp_sent<vp_n) {
        vp_job *job=&vp_jobs[vp_sent++];
        job->fence=fence;
        vka_after(fence,vp_done,job);
    }
    while (vt_sent<vt_used) vka_after(fence,vt_report,&vt_queue[vt_sent++]);
}
static void vt_open(vka_img *const images[9], const uint32_t levels[9], const uint32_t bases[9]) {
    vp_begin(images[8],levels[8],bases[8]);
    vt_pass_draw=vt_pass_ui=0; vt_last_fs=0;
    if (!vt.index) return;
    if (rs_scene_depth) vt.scene_passes++;
    if (!rs_window.left) return;
    memset(vt_views,0,sizeof vt_views);
    for (unsigned j=0;j<9;j++) {
        const vka_img *im=images[j];
        if (!im || !im->img || im->samples!=1 || im->depth!=1 || im->base || im->lvk || im->vbind || im->gl_ahb ||
            levels[j] || bases[j]>=im->layers || !(im->usage&VK_IMAGE_USAGE_TRANSFER_SRC_BIT) ||
            (im->cflags & (VK_IMAGE_CREATE_SPARSE_BINDING_BIT|VK_IMAGE_CREATE_PROTECTED_BIT)) ||
            (!vkrs_matches(vka_rs_q,im->d.width,im->d.height) && !(j==0 && im->d.width==1920 && im->d.height==1080)) ||
            !vt_format(im->f.vk) ||
            R.area.offset.x || R.area.offset.y || R.area.extent.width!=im->w || R.area.extent.height!=im->h) continue;
        if (j<8 && ((R.c_dc>>j)&1 || !R.catt[j] || R.cnl[j]!=1 || !(im->aspect&VK_IMAGE_ASPECT_COLOR_BIT))) continue;
        if (j==8 && (!R.df || R.dnl!=1 || !(im->aspect&VK_IMAGE_ASPECT_DEPTH_BIT))) continue;
        vt_views[j]=(vt_sample){.image=im->img,.fmt=im->f.vk,.serial=im->serial,.frame=vt.frame,
            .width=im->w,.height=im->h,.layer=bases[j],.channel=j,.depth=j==8,.output_phase=im->d.width==1920};
    }
}
static void vt_end_pass(void) {
    vp_end();
    if (!vt.index || !rs_window.left || !rs_passes || rs_passes>128 || !vt_pass_draw) return;
    unsigned copied=0;
    for (unsigned j=0;j<9 && vt.taps<VT_VIEWS && vt_used<VT_SHOTS*VT_VIEWS;j++) {
        vt_sample a=vt_views[j]; if (!a.image || (a.depth && !R.dwrote)) continue;
        if (a.output_phase) {
            if (!vt.output || vt.output!=a.serial || vt.output_passes>=3) continue;
            a.output_phase=vt.output_passes+1;
        } else if (vt.taps-vt.output_passes>=VT_VIEWS-3) continue;
        if (R.ncolor>=3 && vt_pass_draw<8 && vt_format(a.fmt)!=2) continue;
        unsigned k=0;
        for (;k<vt.taps;k++) {
            const vt_sample *b=&vt_queue[vt_used-1-k];
            if (a.serial==b->serial && a.layer==b->layer && a.fmt==b->fmt && a.output_phase==b->output_phase) break;
        }
        if (k!=vt.taps) continue;
        if (!vt_stage.buf && !vka_static(VT_SHOTS*VT_VIEWS*VT_POINTS*16,16,&vt_stage)) {
            VRED_ONCE("temporal grid: no coherent staging"); break;
        }
        size_t off=vt_used*VT_POINTS*16;
        a.ptr=vt_stage.ptr+off; a.offset=vt_stage.off+off; a.pass=rs_passes;
        VkBufferImageCopy regions[VT_POINTS];
        for (unsigned p=0;p<VT_POINTS;p++) {
            regions[p]=(VkBufferImageCopy){.bufferOffset=a.offset+p*16,
                .imageSubresource={a.depth?VK_IMAGE_ASPECT_DEPTH_BIT:VK_IMAGE_ASPECT_COLOR_BIT,0,a.layer,1},
                .imageOffset={(int32_t)((2*(p%9)+1)*a.width/18),(int32_t)((2*(p/9)+1)*a.height/10),0},
                .imageExtent={1,1,1}};
        }
        vk.vkCmdCopyImageToBuffer(g_cb,a.image,VK_IMAGE_LAYOUT_GENERAL,vt_stage.buf,VT_POINTS,regions);
        vt_queue[vt_used++]=a; vt.taps++; copied++; if (a.output_phase) vt.output_passes++;
    }
    if (copied) vka_barrier(g_cb);
    VLOG("temporal: pass f=%llu p=%u recorded=%u hud_like=%u depth_written=%d color_load=%u grids=%u",
        (unsigned long long)vt.frame,rs_passes,vt_pass_draw,vt_pass_ui,R.dwrote,(unsigned)R.c_load,copied);
}
// Only count one-to-one geometry matches. Reused geometry, instancing, skinning and indirect draws
// cannot identify an object from a buffer address. No raw addresses or IDs are written to the log.
typedef struct { uint64_t hash; unsigned count; } vt_mesh;
static vt_mesh vt_meshes[2][2048];
static unsigned vt_bank,vt_overflow;
static void vt_mesh_frame(void) {
    if (vt.index) {
        unsigned unique=0,dup=0,pairs=0;
        for (unsigned k=0;k<2048;k++) {
            vt_mesh a=vt_meshes[vt_bank][k];
            if (!a.count) continue;
            if (a.count>1) { dup++; continue; }
            unique++;
            if (vt.index==1 || vt_old.frame+1!=vt.frame) continue;
            for (unsigned j=0;j<16;j++) {
                vt_mesh b=vt_meshes[1-vt_bank][(a.hash+j)&2047];
                if (!b.count) break;
                if (a.hash==b.hash) { pairs+=b.count==1; break; }
            }
        }
        VLOG("temporal: geometry f=%llu unique=%u repeated=%u pairs=%u overflow=%u",
             (unsigned long long)vt.frame,unique,dup,pairs,vt_overflow);
        vt_bank^=1; vt_overflow=0; memset(vt_meshes[vt_bank],0,sizeof vt_meshes[0]);
    }
}
static void vt_draw(const vka_dstate *d, vka_shader *const sh[VKA_NSTAGE], const p_draw *dw, const p_draw_idx *di) {
    if (!vt.index || !R.on || d->rast_discard || !sh[1]) return;
    vt_pass_draw++; vt.draws++;
    uint64_t vs=sh[0]?sh[0]->key:0, fs=sh[1]->key;
    int test=R.df && d->ds.dt, write=test && d->ds.dw, blend=d->color.blend_en&1;
    unsigned state=blend | (test<<1) | (write<<2) | ((unsigned)d->ds.df<<3);
    int change=vt_pass_draw==1 || fs!=vt_last_fs || state!=vt_last_state;
    vt_last_fs=fs; vt_last_state=state;
    int count=dw?dw->count:di->count, indirect=!!(dw?dw->ind:di->ind);
    if (rs_scene_depth && vs && test) {
        vp_note(d,vs);
        if (vt.pose_draws<16 && (vt.pose_draws<3 || vs!=vt.last_vs || fs!=vt.last_fs || vt_pass_draw==1)) {
            if (!vt.pose_draws) VLOG("temporal: viewport f=%llu guest=1440x810 has=%d xy=%.7g,%.7g wh=%.7g,%.7g depth_range=%.6g,%.6g compare=%u origin_ll=%d",
                (unsigned long long)vt.frame,d->has_vp,d->vp[0][0],d->vp[0][1],d->vp[0][2],d->vp[0][3],d->dr[0],d->dr[1],(unsigned)d->ds.df,vka_origin_ll());
            vt_scan(sh[0],0); vt_scan(sh[1],1);
            vt.pose_draws++; vt.last_vs=vs; vt.last_fs=fs;
        }
        if (di && !indirect && di->instances<=1 && di->ibuf && count>=3) {
            uint64_t h=vs;
            uint64_t key[]={di->ibuf,di->itype,di->base_vertex,di->base_instance,count,d->vbuf[0].address,fs};
            for (unsigned i=0;i<sizeof key/sizeof *key;i++) h=(h^key[i])*1099511628211ULL;
            h^=h>>32;
            unsigned j=0;
            for (;j<16;j++) {
                vt_mesh *a=&vt_meshes[vt_bank][(h+j)&2047];
                if (!a->count || a->hash==h) { a->hash=h; a->count++; break; }
            }
            vt_overflow+=j==16;
        }
    }
    if (!rs_window.left || !R.ncolor || !R.catt[0] || rs_passes>128) return;
    const vka_img *dst=R.catt[0];
    if (dst->d.width!=1920 || dst->d.height!=1080) return;
    int transition=0;
    if (change && vt.hud_lines<48) for (int i=0;i<g_wk.n[1];i++) {
        const vka_res *r=&g_wk.r[1][i]; vka_rs_input x;
        if (r->what!=VKA_R_TEX || !vka_tex_rs_input(r->tid,&x)) continue;
        if (x.w==1440 && x.h==810 && (!vt.output || (!blend && !write))) {
            vt.output=dst->serial; vt.source=x.serial; transition=1; break;
        }
    }
    if (dst->serial!=vt.output || !vt.output) return;
    int score=vt_hud(1,blend,test,write,!indirect && count>0 && count<=6);
    if (score>=4 && !transition) { vt.hud++; vt_pass_ui++; }
    if (!change) return;
    vt.changes++;
    if (vt.hud_lines>=48) return;
    vt.hud_lines++;
    VLOG("temporal: composition f=%llu p=%u draw=%u dst=%llu scene_src=%llu transition=%d vs=%016llx fs=%016llx blend=%d ztest=%d zwrite=%d count=%d indirect=%d score=%d",
        (unsigned long long)vt.frame,rs_passes,vt_pass_draw,(unsigned long long)vt.output,(unsigned long long)vt.source,
        transition,(unsigned long long)vs,(unsigned long long)fs,blend,test,write,count,indirect,score);
}
static void vt_dispatch(const vka_shader *s, const p_dispatch *dp) {
    if (!rs_window.left || !s || vt.cs>=32) return;
    for (int i=0;i<g_wk.n[5] && vt.cs<32;i++) {
        const vka_res *r=&g_wk.r[5][i]; vka_rs_input x;
        if (r->what!=VKA_R_IMG || !(r->flags&(DMSH_VK_BF_RW|DMSH_VK_BF_ATOMIC)) ||
            !vka_tex_rs_input(r->tid,&x) || x.w<640 || x.h<360) continue;
        vt.cs++;
        VLOG("temporal: storage f=%llu cs=%u shader=%016llx binding=%u serial=%llu vk=%u guest=%ux%u groups=%d,%d,%d indirect=%d",
            (unsigned long long)vt.frame,rs_compute,(unsigned long long)s->key,(unsigned)r->binding,(unsigned long long)x.serial,
            (unsigned)x.format,x.w,x.h,dp->x,dp->y,dp->z,!!dp->ind);
    }
}
