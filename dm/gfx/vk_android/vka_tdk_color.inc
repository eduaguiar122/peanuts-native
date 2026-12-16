// Learn the tail of large color passes from the prior replay frame. Frame-local
// pass numbers only schedule samples. They never imply that two images are aliases.
enum { TC_TAIL=6, TC_LIMIT=14, TC_EXTRA=12, TC_BYTES=16*TD_POINTS, TC_CAP=TD_PHASES*3*(TC_LIMIT+TC_EXTRA) };
typedef struct {
    uint64_t frame, serial, fence;
    uint32_t phase, pass, slot, layer, generation, w,h;
    VkFormat fmt;
    VkImage img;
    uint8_t *data;
} tc_sample;
static struct {
    unsigned prev[TC_TAIL], tail[TC_TAIL], count, start, first, extra;
    tc_sample views[8];
} tc;
static tc_sample tc_jobs[TC_CAP];
static vka_span tc_mem;
static unsigned tc_used,tc_sent;
static void tc_frame(void) {
    if (tdw.step) memcpy(tc.prev,tc.tail,sizeof tc.tail);
    else memset(tc.prev,0,sizeof tc.prev);
    memset(tc.tail,0,sizeof tc.tail);
    tc.count=tc.first=tc.extra=0; tc.start=tc_used;
}
static void tc_begin(vka_img *const images[9],const uint32_t levels[9],const uint32_t bases[9]) {
    memset(tc.views,0,sizeof tc.views);
    if (R.area.offset.x || R.area.offset.y) return;
    for (unsigned i=0;i<R.ncolor;i++) {
        const vka_img *im=images[i];
        if (!im || !im->img || im->w<320 || im->h<180 || im->w<=im->h || !im->pose_generation ||
            im->w!=R.area.extent.width || im->h!=R.area.extent.height || !R.catt[i] ||
            im->samples!=1 || im->depth!=1 || im->base || im->lvk || im->rs || im->vbind || im->gl_ahb || im->par ||
            !(im->usage&VK_IMAGE_USAGE_TRANSFER_SRC_BIT) || !(im->aspect&VK_IMAGE_ASPECT_COLOR_BIT) ||
            (im->cflags&(VK_IMAGE_CREATE_SPARSE_BINDING_BIT|VK_IMAGE_CREATE_PROTECTED_BIT)) ||
            levels[i] || bases[i]>=im->layers || R.cnl[i]!=1 || ((R.c_dc>>i)&1) ||
            (!vt_format(R.cf[i]) && R.cf[i]!=VK_FORMAT_B10G11R11_UFLOAT_PACK32)) continue;
        if (i==0 && im->w>=640 && R.ncolor==1) {
            memmove(tc.tail,tc.tail+1,sizeof tc.tail-sizeof tc.tail[0]);
            tc.tail[TC_TAIL-1]=td.passes;
        }
        if (!td.graph && (i || R.cf[i]!=VK_FORMAT_B10G11R11_UFLOAT_PACK32)) continue;
        tc.views[i]=(tc_sample){tdw.frame,im->serial,0,tdw.phase,td.passes,i,bases[i],im->pose_generation,
            im->w,im->h,R.cf[i],im->img,NULL};
    }
}
static void tc_end(void) {
    if (!td.graph) return;
    unsigned tail=0,copied=0;
    for (unsigned i=0;i<TC_TAIL;i++) tail|=tc.prev[i]==td.passes;
    // Pass numbers move across frames. Reserve independent capacity for
    // single-target output-sized views, including repeated writes to C0.
    int output=R.ncolor==1 && tc.views[0].img && tc.views[0].w>=1280 &&
        tc.views[0].h>=720 && (tc.views[0].fmt==VK_FORMAT_R8G8B8A8_UNORM ||
                             tc.views[0].fmt==VK_FORMAT_R8G8B8A8_SRGB);
    int extra=output && tc.extra<TC_EXTRA;
    if (!extra && !tail && R.ncolor<2 && (!tc.views[0].layer || tc.count>=TC_LIMIT-TC_TAIL)) return;
    for (unsigned i=0;i<R.ncolor && (extra || tc.count<TC_LIMIT) && tc_used<TC_CAP;i++) {
        tc_sample v=tc.views[i];
        if (!v.img || (!extra && !tail && tc.count>=TC_LIMIT-TC_TAIL)) continue;
        unsigned j=tc.start;
        for (;j<tc_used;j++) if (tc_jobs[j].serial==v.serial && tc_jobs[j].generation==v.generation &&
                tc_jobs[j].layer==v.layer && tc_jobs[j].fmt==v.fmt) break;
        if (j<tc_used && !tail && !extra) continue;
        if (!tc_mem.buf && !vka_static(TC_BYTES*TC_CAP,16,&tc_mem)) return;
        v.data=tc_mem.ptr+tc_used*TC_BYTES;
        VkBufferImageCopy copy[TD_POINTS];
        for (unsigned k=0;k<TD_POINTS;k++) copy[k]=(VkBufferImageCopy){
            .bufferOffset=tc_mem.off+tc_used*TC_BYTES+16*k,
            .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,v.layer,1},
            .imageOffset={(int32_t)((2*(k%9)+1)*v.w/18),(int32_t)((2*(k/9)+1)*v.h/10),0},.imageExtent={1,1,1}};
        vk.vkCmdCopyImageToBuffer(g_cb,v.img,VK_IMAGE_LAYOUT_GENERAL,tc_mem.buf,TD_POINTS,copy);
        tc_jobs[tc_used++]=v;
        if (extra) tc.extra++; else tc.count++;
        copied++;
    }
    if (copied) vka_barrier(g_cb);
}
static void tc_done(void *arg) {
    tc_sample *v=arg;
    unsigned channels=v->fmt==VK_FORMAT_B10G11R11_UFLOAT_PACK32?3:vt_format(v->fmt);
    float lo[4]={0},hi[4]={0}; double mean[4]={0}; unsigned valid=0,zero=0,mid=0;
    for (unsigned i=0;i<TD_POINTS;i++) {
        uint8_t *p=v->data+16*i;
        float z[4]={0};
        if (channels==3) {
            uint32_t a; memcpy(&a,p,4);
            z[0]=vt_half((a&2047)<<4); z[1]=vt_half(((a>>11)&2047)<<4); z[2]=vt_half((a>>22)<<5);
        } else for (unsigned j=0;j<channels;j++) z[j]=vt_value(v->fmt,p,j);
        if (!vt_finite(z[0]) || !vt_finite(z[1]) || !vt_finite(z[2]) || !vt_finite(z[3])) continue;
        for (unsigned j=0;j<channels;j++) {
            if (!valid || z[j]<lo[j]) lo[j]=z[j];
            if (!valid || z[j]>hi[j]) hi[j]=z[j];
            mean[j]+=z[j];
        }
        valid++; zero+=fabsf(z[0])+fabsf(z[1])<.0002f; mid+=fabsf(z[0]-.5f)+fabsf(z[1]-.5f)<.0042f;
    }
    if (valid) for (unsigned j=0;j<channels;j++) mean[j]/=valid;
    // Store 45 RGB triplets only for eligible C0 views. These are encoded
    // channel values, not linear light. The analyzer joins them after sorting.
    char rgb[TD_POINTS*6+1]="";
    if (!v->slot && v->w>=1280 && v->h>=720 &&
        (v->fmt==VK_FORMAT_R8G8B8A8_UNORM || v->fmt==VK_FORMAT_R8G8B8A8_SRGB)) {
        const char hex[]="0123456789abcdef";
        for (unsigned i=0;i<TD_POINTS;i++) for (unsigned c=0;c<3;c++) {
            unsigned x=v->data[16*i+c];
            rgb[6*i+2*c]=hex[x>>4]; rgb[6*i+2*c+1]=hex[x&15];
        }
    }
    VLOG("tdk: color ns=%llu tid=%d phase=%u f=%llu submit=%llu p=%u slot=%u serial=%llu gen=%u layer=%u vk=%u channels=%u valid=%u zero_rg=%u mid_rg=%u min=%.5g,%.5g,%.5g,%.5g max=%.5g,%.5g,%.5g,%.5g mean=%.5g,%.5g,%.5g,%.5g rect=%ux%u rgb=%s",
        td_time(),(int)gettid(),v->phase,(unsigned long long)v->frame,(unsigned long long)v->fence,v->pass,v->slot,
        (unsigned long long)v->serial,v->generation,v->layer,(unsigned)v->fmt,channels,valid,zero,mid,
        lo[0],lo[1],lo[2],lo[3],hi[0],hi[1],hi[2],hi[3],mean[0],mean[1],mean[2],mean[3],v->w,v->h,rgb[0]?rgb:"none");
    memset(v->data,0,TC_BYTES);
}
