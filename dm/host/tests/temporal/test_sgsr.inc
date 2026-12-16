// Run the production ring ABI, shaders, ping-pong and asynchronous readback.
static uint32_t vka_mem_type(uint32_t bits,VkMemoryPropertyFlags want,VkMemoryPropertyFlags avoid) {
    VkPhysicalDeviceMemoryProperties p;
    vkGetPhysicalDeviceMemoryProperties(gpu,&p);
    for (uint32_t i=0;i<p.memoryTypeCount;i++)
        if ((bits&(1u<<i)) && (p.memoryTypes[i].propertyFlags&(want|avoid))==want) return i;
    return UINT32_MAX;
}
static void vka_img_barrier(VkCommandBuffer cmd,VkImage image,VkImageAspectFlags aspect,VkImageLayout a,VkImageLayout b) {
    VkImageMemoryBarrier im={K(IMAGE_MEMORY_BARRIER),.oldLayout=a,.newLayout=b,.image=image,.subresourceRange={aspect,0,1,0,1},
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstAccessMask=VK_ACCESS_MEMORY_WRITE_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,NULL,0,NULL,1,&im);
}
// Exercise both encoder paths, copying each argument before consuming it.
static unsigned stamp_calls;
static int vka_enc_call(void (*fn)(const void *),const void *arg,size_t n) {
    if (!(stamp_calls++ & 1)) return 0;
    uint64_t copy[8];
    assert(n<=sizeof copy);
    memcpy(copy,arg,n);
    fn(copy);
    return 1;
}
#define vka_barrier(c) barrier()
#include "../../../gfx/vk_android/vka_tdk_sgsr_gpu.inc"
#undef vka_barrier
static void sgsr_record(unsigned qi) {
    V.pd=gpu; V.qf=qi;
    vka_span *s=&ts_gpu.store;
    s->off=V.props.limits.minStorageBufferOffsetAlignment;
    VkMemoryRequirements req;
    V(vkCreateBuffer(d,&(VkBufferCreateInfo){K(BUFFER_CREATE_INFO),.size=s->off+4ull*TS_RING+TD_COUNT*TS_BYTES,
        .usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT},NULL,&s->buf));
    vkGetBufferMemoryRequirements(d,s->buf,&req);
    allocate(N+2,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    V(vkBindBufferMemory(d,s->buf,mem[N+2],0));
    void *base;
    V(vkMapMemory(d,mem[N+2],0,VK_WHOLE_SIZE,0,&base));
    s->ptr=(uint8_t *)base+s->off;
    memset(s->ptr,0xff,4ull*TS_RING+TD_COUNT*TS_BYTES);
    tv_push pc=tests[0];
    for (unsigned i=1;i<=4;i++) {
        uint32_t *rgb=(uint32_t *)s->ptr+i*TS_N;
        // R=1 G=.5 B=.25, tonemapped by 2.
        for (unsigned j=0;j<TS_N;j++) rgb[j]=(15u<<6)|(14u<<17)|(13u<<27);
        if (i==3) vkCmdFillBuffer(cb,tv_gpu.store.buf,tv_gpu.store.off+4ull*pc.field,8ull*TS_N,0);
        else tv_dispatch(cb,&pc);
        barrier();
        assert(ts_dispatch(cb,i,&pc,i==1 || i==4));
    }
    tv_dispatch(cb,&tests[ntests-1]); barrier();
    VkMemoryBarrier host={K(MEMORY_BARRIER),.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
}
static void sgsr_check(void) {
    uint64_t times[4][2]={{254,1},{1,1},{5,1},{10,1}};
    double us[3]={0};
    assert(ts_decode(times,255,1000,us) && us[0]==3 && us[1]==4 && us[2]==5);
    times[2][1]=0; assert(!ts_decode(times,255,1000,us));
    times[2][1]=1; times[3][0]=4; assert(!ts_decode(times,255,1000,us));
    times[3][0]=5; assert(!ts_decode(times,255,1000,us));
    times[3][0]=10; assert(!ts_decode(times,255,1e9,us));
    if (ts_gpu.queries) assert(stamp_calls==16);
    for (unsigned i=1;i<=4;i++) {
        unsigned rejected=0,used=0;
        double t[3]={0};
        int timed=ts_times(i,t);
        for (unsigned j=0;j<TS_GRID;j++) {
            uint16_t p[4];
            memcpy(p,ts_gpu.store.ptr+4ull*TS_RING+i*TS_BYTES+j*8,8);
            for (int k=0;k<3;k++) assert(fabsf(vt_half(p[k])-.5f/(1<<k))<.005f);
            uint32_t pair[2],o=TS_RING+i*(TS_BYTES/4)+2*(TS_GRID+j);
            memcpy(pair,ts_gpu.store.ptr+4ull*o,8);
            assert(pair[1]==(0x5a000000u|o) && vt_half(pair[0]&65535)<.005f);
            float h=vt_half(p[3]);
            assert(h==-1 || (h>=0 && h<=1));
            rejected+=h<0; used+=h>0;
        }
        printf("TDK SGSR2 1920x1080 frame %u rejected %u history %u timestamp %d\n",i,rejected,used,timed);
        assert(i==2 ? used>0 : !used);
        if (i==3) assert(rejected==TS_GRID);
    }
    if (ts_gpu.queries) vkDestroyQueryPool(d,ts_gpu.queries,NULL);
    vkDestroyDescriptorPool(d,ts_gpu.pool,NULL);
    for (int i=0;i<3;i++) vkDestroyPipeline(d,ts_gpu.pipe[i],NULL);
    vkDestroyPipelineLayout(d,ts_gpu.layout,NULL);
    vkDestroyDescriptorSetLayout(d,ts_gpu.dsl,NULL);
    for (int i=0;i<2;i++) vkDestroySampler(d,ts_gpu.sampler[i],NULL);
    ts_release_images(NULL);
    vkUnmapMemory(d,mem[N+2]); vkDestroyBuffer(d,ts_gpu.store.buf,NULL); vkFreeMemory(d,mem[N+2],NULL);
}
