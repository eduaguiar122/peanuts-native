// A bounded GPU snapshot of the first eligible single-layer reverse-Z prepass.
// Record the exact buffer ranges used in descriptor writes. No reading guest
// mappings after submission, no recycling slots and no blocking the replay.
enum { VP_BIND=24, VP_BYTES=256, VP_STRIDE=VP_BIND*VP_BYTES+2*VT_POINTS*4, VP_MAX=2*VT_TRACK };
typedef struct {
    VkBuffer src;
    VkDeviceSize off;
    uint64_t shader;
    unsigned bind, bytes;
} vp_range;
typedef struct {
    vt_view v;
    VkImage depth;
    uint64_t fence;
    vp_range ranges[VP_BIND];
    unsigned n, rejected, mismatch, voters, valid, stencil;
    uint8_t *data;
    vt_camera camera;
    uint64_t votes[VP_BIND];
} vp_job;
static vp_job vp_open, vp_jobs[VP_MAX];
static unsigned vp_n, vp_sent;
static uint8_t vp_ready[VP_MAX];
static vka_span vp_mem;

static void vp_begin(const vka_img *im, unsigned level, unsigned layer) {
    vp_open.depth=VK_NULL_HANDLE;
    if (!vt.index || !rs_scene_depth || !im || !im->img || !im->pose_generation ||
        im->samples!=1 || im->depth!=1 || im->base || im->lvk || im->vbind || im->gl_ahb ||
        im->f.vk!=VK_FORMAT_D24_UNORM_S8_UINT || im->w!=im->d.width || im->h!=im->d.height ||
        !(im->usage&VK_IMAGE_USAGE_TRANSFER_SRC_BIT) || !(im->aspect&VK_IMAGE_ASPECT_DEPTH_BIT) ||
        (im->cflags&(VK_IMAGE_CREATE_SPARSE_BINDING_BIT|VK_IMAGE_CREATE_PROTECTED_BIT)) ||
        level || layer>=im->layers || R.dnl!=1 || R.area.offset.x || R.area.offset.y ||
        R.area.extent.width!=im->w || R.area.extent.height!=im->h ||
        vp_n>=VP_MAX || (vp_n && vp_jobs[vp_n-1].v.frame==vt.frame)) return;
    for (unsigned i=0;i<R.ncolor;i++) if (R.catt[i]) return;
    vp_open=(vp_job){.depth=im->img,.v={vt.frame,im->serial,im->pose_generation,vt_shot,layer,0,0},
        .stencil=!!R.sf && (im->aspect&VK_IMAGE_ASPECT_STENCIL_BIT)};
}
static void vp_note(const vka_dstate *d, uint64_t vs) {
    vp_job *p=&vp_open;
    if (!p->depth || !vs || !d->has_vp || !d->ds.dw || d->ds.df!=NVN_DEPTH_FUNC_GEQUAL ||
        d->vp[0][0]!=0 || d->vp[0][1]!=0 || d->dr[0]!=0 || d->dr[1]!=1 || vka_origin_ll()) return;
    float w=d->vp[0][2], h=d->vp[0][3];
    if (!(w>=16 && w<=1440 && h>=9 && h<=810) || (unsigned)w!=w || (unsigned)h!=h) return;
    if (p->v.w && (p->v.w!=w || p->v.h!=h)) { p->mismatch=1; return; }
    p->v.w=(unsigned)w; p->v.h=(unsigned)h;
    for (int i=0;i<g_wk.n[0] && p->n<VP_BIND;i++) {
        const vka_res *r=&g_wk.r[0][i];
        if (r->what!=VKA_R_BUF || r->desc!=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER || !r->addr) continue;
        const VkDescriptorBufferInfo *bi=NULL;
        for (unsigned k=0;k<g_w.n;k++) {
            const VkWriteDescriptorSet *u=&g_w.w[k];
            if (u->descriptorType==VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER && g_w.ad[k]==r->addr &&
                u->dstBinding==r->binding && u->dstArrayElement==r->elem) { bi=u->pBufferInfo; break; }
        }
        if (!bi || !bi->buffer || bi->buffer==g_zero.buf || bi->offset%4 || bi->range<64 || bi->range==VK_WHOLE_SIZE) {
            p->rejected++; continue;
        }
        unsigned j=0;
        for (;j<p->n;j++) if (p->ranges[j].shader==vs && p->ranges[j].bind==r->binding) break;
        if (j<p->n) continue;
        unsigned bytes=bi->range<VP_BYTES?(unsigned)bi->range&~3u:VP_BYTES;
        p->ranges[p->n++]=(vp_range){bi->buffer,bi->offset,vs,r->binding,bytes};
    }
}
static void vp_end(void) {
    vp_job *p=&vp_open;
    if (!p->depth) return;
    if (!p->n || !R.dwrote || R.swrite || p->mismatch) {
        VLOG("temporal: skip f=%llu descriptors=%u rejected=%u written=%d storage=%d rect_mismatch=%u",
             (unsigned long long)p->v.frame,p->n,p->rejected,R.dwrote,R.swrite,p->mismatch);
        return;
    }
    if (!vp_mem.buf && !vka_static(VP_STRIDE*VP_MAX,16,&vp_mem)) { VRED_ONCE("pose: staging failed"); return; }
    VkDeviceSize base=vp_mem.off+vp_n*VP_STRIDE;
    p->data=vp_mem.ptr+vp_n*VP_STRIDE;
    vka_barrier(g_cb);
    for (unsigned i=0;i<p->n;i++) {
        const vp_range *r=&p->ranges[i];
        VkBufferCopy copy={r->off,base+i*VP_BYTES,r->bytes};
        vk.vkCmdCopyBuffer(g_cb,r->src,vp_mem.buf,1,&copy);
    }
    for (unsigned aspect=0;aspect<=p->stencil;aspect++) {
        VkBufferImageCopy copies[VT_POINTS];
        for (unsigned i=0;i<VT_POINTS;i++) {
            copies[i]=(VkBufferImageCopy){.bufferOffset=base+VP_BIND*VP_BYTES+4*(aspect*VT_POINTS+i),
                .imageSubresource={aspect?VK_IMAGE_ASPECT_STENCIL_BIT:VK_IMAGE_ASPECT_DEPTH_BIT,0,p->v.layer,1},
                .imageOffset={(int32_t)((2*(i%9)+1)*p->v.w/18),(int32_t)((2*(i/9)+1)*p->v.h/10),0},
                .imageExtent={1,1,1}};
        }
        vk.vkCmdCopyImageToBuffer(g_cb,p->depth,VK_IMAGE_LAYOUT_GENERAL,vp_mem.buf,VT_POINTS,copies);
    }
    vka_barrier(g_cb);
    vp_jobs[vp_n++]=*p;
}
// Require numerical agreement of the entire transform across independent VS keys.
// Repeated use of a single shader or a matching field of view alone is insufficient.
static void vp_vote_stride(vp_job *p, unsigned stride, int reverse) {
    typedef struct {vt_camera c; uint32_t mask;} group;
    group groups[48]; unsigned ng=0;
    for (unsigned i=0;i<p->n;i++) {
        const vp_range *r=&p->ranges[i]; unsigned k=0;
        while (k<i && p->ranges[k].shader!=r->shader) k++;
        for (unsigned a=0;a+64<=r->bytes;a+=16) {
            float m[16]; memcpy(m,p->data+i*stride+a,64);
            for (int t=0;t<2;t++) {
                vt_camera c;
                if (!vt_decode(m,t,(float)p->v.w/p->v.h,&c) || c.projection || (reverse ? (c.b<=0 || c.a>0) : (c.b>=0 || c.a<0))) continue;
                unsigned j=0;
                for (;j<ng;j++) {
                    unsigned l=0;
                    while (l<16 && fabsf(c.m[l]-groups[j].c.m[l])<=1e-6f) l++;
                    if (l==16) break;
                }
                if (j==ng) {
                    if (ng==48) { p->valid=0; return; }
                    groups[ng++]=(group){c,0};
                }
                groups[j].mask|=1u<<k;
            }
        }
    }
    for (unsigned j=0;j<ng;j++) {
        unsigned n=(unsigned)__builtin_popcount(groups[j].mask);
        if (n==p->voters) p->valid=0;
        if (n<=p->voters) continue;
        p->valid=n>=2; p->voters=n; p->camera=groups[j].c;
        unsigned k=0;
        for (unsigned i=0;i<p->n;i++) if (groups[j].mask&(1u<<i)) p->votes[k++]=p->ranges[i].shader;
    }
}
static void vp_pair(const vp_job *a,const vp_job *b) {
    if (a->v.frame+1!=b->v.frame || a->v.shot!=b->v.shot) return;
    unsigned common=0;
    for (unsigned i=0;i<a->voters;i++) for (unsigned j=0;j<b->voters;j++) common+=a->votes[i]==b->votes[j];
    float tr[16]={0};
    const char *reason=!vt_same_view(&a->v,&b->v)?"view":!a->valid || !b->valid?"matrix":
        common<2?"sources":!vt_reproject(&b->camera,&a->camera,tr)?"inverse":"ok";
    unsigned n=0; float mx=0,my=0,mag=0; char map[256]=""; size_t len=0;
    if (reason[0]=='o') {
        for (unsigned i=0;i<VT_POINTS;i++) {
            float x=(2*(i%9)+1)*b->v.w/18+.5f, y=(2*(i/9)+1)*b->v.h/10+.5f;
            float z=vt_value(VK_FORMAT_D24_UNORM_S8_UINT,b->data+VP_BYTES*VP_BIND+4*i,0);
            float mv[2],pz;
            if (!vt_motion(tr,x,y,z,b->v.w,b->v.h,mv,&pz)) continue;
            mx+=mv[0]; my+=mv[1]; mag+=hypotf(mv[0],mv[1]); n++;
        }
        for (int i=0;i<16 && len<sizeof map;i++)
            len+=(size_t)snprintf(map+len,sizeof map-len,"%s%.8g",i?",":" prev_clip=",tr[i]);
    }
    VLOG("temporal: reproj f=%llu prev=%llu gate=%s common=%u points=%u prev_minus_cur_px=%.5g,%.5g mean_length=%.5g%s",
        (unsigned long long)b->v.frame,(unsigned long long)a->v.frame,reason,common,n,n?mx/n:0,n?my/n:0,n?mag/n:0,map);
}
static void vp_done(void *arg) {
    vp_job *p=arg;
    vp_vote_stride(p,VP_BYTES,1);
    float j[2]; vt_halton((unsigned)p->v.frame,8,j);
    unsigned bins[256]={0},labels=0,nonzero=0;
    if (p->stencil) for (unsigned i=0;i<VT_POINTS;i++) {
        uint8_t b=p->data[VP_BYTES*VP_BIND+4*(VT_POINTS+i)];
        labels+=bins[b]++==0; nonzero+=b!=0;
    }
    VLOG("temporal: pose f=%llu shot=%u submit=%llu serial=%llu gen=%llu rect=%ux%u descriptors=%u rejected=%u votes=%u consensus=%u center_px=%.8g,%.8g proposed_jitter_px=%.6g,%.6g applied=0 stencil=%u labels=%u nonzero=%u",
        (unsigned long long)p->v.frame,p->v.shot,(unsigned long long)p->fence,(unsigned long long)p->v.serial,
        (unsigned long long)p->v.generation,p->v.w,p->v.h,p->n,p->rejected,p->voters,p->valid,
        p->camera.center[0]*p->v.w*.5f,p->camera.center[1]*p->v.h*.5f,j[0],j[1],p->stencil,labels,nonzero);
    // The range belongs to this job alone. Only derived data and grid values are needed from here on.
    memset(p->data,0,VP_BIND*VP_BYTES);
    static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&lock);
    unsigned k=(unsigned)(p-vp_jobs);
    if (k && vp_ready[k-1]) vp_pair(&vp_jobs[k-1],p);
    if (k+1<VP_MAX && vp_ready[k+1]) vp_pair(p,&vp_jobs[k+1]);
    vp_ready[k]=1;
    pthread_mutex_unlock(&lock);
}
