// Run the same Vulkan pipeline, layout and embedded module as Android.
// Fixed synthetic depth, including a disoccluded sample and an undefined one.
enum { TD_COUNT=256, TV_W=1440, TV_H=810 };
typedef struct { VkBuffer buf; uint8_t *ptr; VkDeviceSize off; } vka_span;
static struct {VkPhysicalDeviceProperties props; VkDevice dev; VkPhysicalDevice pd; unsigned qf;} V;
#define TV_FUNCS(X) X(vkCreateDescriptorSetLayout) X(vkCreatePipelineLayout) X(vkCreateShaderModule) \
    X(vkCreateComputePipelines) X(vkDestroyShaderModule) X(vkCreateDescriptorPool) X(vkAllocateDescriptorSets) \
    X(vkUpdateDescriptorSets) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) X(vkCmdDispatch) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetDeviceProcAddr) X(vkGetPhysicalDeviceFormatProperties) \
    X(vkCreateImage) X(vkGetImageMemoryRequirements) X(vkAllocateMemory) X(vkBindImageMemory) X(vkCreateImageView) \
    X(vkDestroyImageView) X(vkDestroyImage) X(vkFreeMemory) X(vkCreateSampler) X(vkCmdClearColorImage) X(vkCmdCopyImageToBuffer) X(vkCmdPipelineBarrier)
#define TV_PTR(f) PFN_##f f;
#define TV_FN(f) f,
static struct {TV_FUNCS(TV_PTR)} vk={TV_FUNCS(TV_FN)};
static VkDeviceMemory tv_mem;
static int vka_static(VkDeviceSize size,VkDeviceSize align,vka_span *s) {
    VkMemoryRequirements req;
    s->off=align;
    V(vkCreateBuffer(d,&(VkBufferCreateInfo){K(BUFFER_CREATE_INFO),.size=size+align,
        .usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT},NULL,&s->buf));
    vkGetBufferMemoryRequirements(d,s->buf,&req);
    allocate(N+1,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    tv_mem=mem[N+1];
    V(vkBindBufferMemory(d,s->buf,tv_mem,0));
    void *p;
    V(vkMapMemory(d,tv_mem,0,VK_WHOLE_SIZE,0,&p));
    s->ptr=(uint8_t *)p+align;
    return 1;
}
#include "../../../gfx/vk_android/vka_tdk_motion_gpu.inc"
static tv_push tests[TD_COUNT];
static unsigned ntests;
static void motion_record(void) {
    V.dev=d;
    vkGetPhysicalDeviceProperties(gpu,&V.props);
    assert(tv_create(TV_W,TV_H));
    unsigned n=tv_gpu.pixels;
    uint32_t *z=(uint32_t *)tv_gpu.store.ptr;
    for (unsigned i=0;i<2*n;i++) z[i]=0x7f008000u;
    // Inclined plane translated down six raster pixels in the previous frame.
    for (int y=0;y<TV_H;y++) for (int x=900;x<TV_W;x++) {
        z[y*TV_W+x]=100000+y*1000;
        z[n+y*TV_W+x]=100000+(y-6)*1000;
    }
    z[16*TV_W+16]=0;
    z[400*TV_W+688]=0;
    z[n+80*TV_W+80]=0x004000u;
    for (unsigned j=0;j<3;j++) for (unsigned i=0;i<3;i++) z[n+(47+j)*TV_W+47+i]=0x004000u;
    FILE *extra=getenv("TD_MOTION_MATRICES")?fopen(getenv("TD_MOTION_MATRICES"),"rb"):NULL;
    if (getenv("TD_MOTION_MATRICES")) assert(extra);
    for (unsigned i=0;i<TD_COUNT;i++) {
        tv_push *pc=&tests[i];
        *pc=(tv_push){.w=TV_W,.h=TV_H,.previous=n,.field=TV_PLANES*n,.sample_base=(TV_PLANES+2)*n+TV_SAMPLE_WORDS*i,.stamp=0x54400000u|(i<<10),.flip_y=(i==1 || i>=3)};
        if (i<3) {
            pc->row[0]=pc->row[5]=pc->row[10]=pc->row[15]=1;
            pc->row[3]=i==0?0:(i==1?40.f:-40.f)/TV_W;
            pc->row[7]=i==0?0:(i==1?-12.f:12.f)/TV_H;
        } else if (!extra || fread(pc->row,sizeof pc->row,1,extra)!=1) break;
        tv_dispatch(cb,pc);
        barrier();
        ntests++;
    }
    if (extra) {assert(feof(extra)); fclose(extra);}
    VkMemoryBarrier host={K(MEMORY_BARRIER),.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
}
static void motion_check(void) {
    unsigned tested=0;
    float worst=0;
    const uint32_t *data=(const uint32_t *)tv_gpu.store.ptr;
    for (unsigned i=0;i<ntests;i++) {
        const tv_push *pc=&tests[i];
        for (unsigned y=16;y<TV_H;y+=160) {
            char row[TV_ROW_BYTES];
            const uint8_t *base=(const uint8_t *)(data+pc->sample_base);
            assert(!tv_row(base,TV_W,y,pc->stamp^1024u,row));
            assert(tv_row(base,TV_W,y,pc->stamp,row) && strlen(row)==9*88);
            if (i==1 && getenv("TD_WITNESS"))
                printf("[dm] [vk] tdk: witness ns=1 tid=1 phase=1 f=3 y=%u data=%s\n",y,row);
        }
        float tr[16]; memcpy(tr,pc->row,sizeof tr);
        vt_raster_matrix(tr,pc->flip_y);
        for (unsigned y=16;y<TV_H;y+=32) for (unsigned x=16;x<TV_W;x+=32) {
            const uint32_t *at=data+pc->sample_base+4*((y>>5)*64+(x>>5));
            float v[3]; memcpy(v,at,12);
            unsigned s=at[3]&7u, alt=(at[3]>>3)&7u, still=(at[3]>>6)&7u;
            assert(alt<=4 && still<=4);
            if (i==1 && x>=960 && x<1376 && y>=48 && y<770) {
                assert(s==3 && alt==4 && fabsf(v[1]-6)<.001f);
                if (y<400) assert(still==4);
            }
            assert((at[3]&~1023u)==pc->stamp && s<=4);
            if ((x==16 && y==16) || (x==688 && y==400)) {
                assert(!s && !alt && !still && (at[3]&512u));
                continue;
            }
            if (!i && x<880 && s!=(x==48 && y==48?4u:x==80 && y==80?2u:3u)) {fprintf(stderr,"unexpected x=%u y=%u s=%u z=%g dx=%g dy=%g\n",x,y,s,v[2],v[0],v[1]); abort();}
            if (s==1 || s==0) continue;
            float m[2],z;
            assert(vt_motion(tr,x+.5f,y+.5f,v[2],TV_W,TV_H,m,&z));
            float e=hypotf(m[0]-v[0],m[1]-v[1]);
            assert(isfinite(e) && e<.05f);
            if (e>worst) worst=e;
            tested++;
        }
    }
    if (ntests==3) {
        unsigned j=TV_PLANES*tv_gpu.pixels+2*(400*TV_W+720);
        // A neighbor supplies motion, but a silhouette must have zero confidence.
        unsigned edge=j-64;
        assert(vt_half(data[edge+1]>>16)==3 && vt_half(data[edge+1]&65535)==0);
        assert(vt_half(data[edge]&65535)==-20 && vt_half(data[edge]>>16)==6);
        assert(vt_half(data[j+1]>>16)==3 && vt_half(data[j+1]&65535)==1 && vt_half(data[j]&65535)==-20 && vt_half(data[j]>>16)==6);
    }
    printf("TDK GPU motion %u full 1440x810 fields, %u CPU comparisons, max error %.7g px\n",ntests,tested,worst);
    vkDestroyPipeline(d,tv_gpu.pipe,NULL); vkDestroyPipelineLayout(d,tv_gpu.layout,NULL);
    vkDestroyDescriptorPool(d,tv_gpu.pool,NULL); vkDestroyDescriptorSetLayout(d,tv_gpu.dsl,NULL);
    vkUnmapMemory(d,tv_mem); vkDestroyBuffer(d,tv_gpu.store.buf,NULL); vkFreeMemory(d,tv_mem,NULL);
}
