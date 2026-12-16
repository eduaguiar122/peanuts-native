// Single replay queue, immutable descriptors. No guest images are ever bound.
// The motion producer owns the field until the next tv_dispatch.
#include "tdk_sgsr_spv.h"
enum { TS_W=1440, TS_H=810, TS_X=1920, TS_Y=1080, TS_N=TS_W*TS_H,
       TS_GRID=16*9, TS_RING=TV_PLANES*TS_N, TS_BYTES=TS_GRID*16,
       TS_BUFFER=4*TS_RING+TD_COUNT*TS_BYTES };
enum {
       TS_YCC, TS_M0, TS_M1, TS_L0, TS_L1, TS_CLIP, TS_H0, TS_H1, TS_OUT, TS_END };
typedef struct { VkImage image; VkDeviceMemory mem; VkImageView view; } ts_image;
static struct {
    int state;
    vka_span store;
    VkDescriptorSetLayout dsl;
    VkDescriptorPool pool;
    VkDescriptorSet set[2][3];
    VkPipelineLayout layout;
    VkPipeline pipe[3];
    VkSampler sampler[2];
    ts_image images[TS_END];
    VkQueryPool queries;
    PFN_vkCmdWriteTimestamp write;
    PFN_vkCmdResetQueryPool reset;
    PFN_vkGetQueryPoolResults get;
    uint64_t mask;
} ts_gpu;

static void ts_clock(void) {
    if (!(V.props.limits.timestampPeriod>0)) return;
    VkQueueFamilyProperties q[32];
    uint32_t n=32;
    vk.vkGetPhysicalDeviceQueueFamilyProperties(V.pd,&n,q);
    if (V.qf>=n || !q[V.qf].timestampValidBits) return;
    ts_gpu.mask=UINT64_MAX>>(64-q[V.qf].timestampValidBits);
    ts_gpu.write=(PFN_vkCmdWriteTimestamp)vk.vkGetDeviceProcAddr(V.dev,"vkCmdWriteTimestamp");
    ts_gpu.reset=(PFN_vkCmdResetQueryPool)vk.vkGetDeviceProcAddr(V.dev,"vkCmdResetQueryPool");
    ts_gpu.get=(PFN_vkGetQueryPoolResults)vk.vkGetDeviceProcAddr(V.dev,"vkGetQueryPoolResults");
    PFN_vkCreateQueryPool create=(PFN_vkCreateQueryPool)vk.vkGetDeviceProcAddr(V.dev,"vkCreateQueryPool");
    VkQueryPoolCreateInfo ci={VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,.queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=4*TD_COUNT};
    if (create && ts_gpu.write && ts_gpu.reset && ts_gpu.get) {
        VkQueryPool pool;
        if (!create(V.dev,&ci,NULL,&pool)) ts_gpu.queries=pool;
    }
}
// Commands and timestamps must reach the same command buffer in FIFO order.
// Each pair has four unique queries for the lifetime of this session.
typedef struct { VkCommandBuffer cb; VkQueryPool pool; unsigned query; } ts_mark;
static void ts_write(const void *arg) {
    const ts_mark *m=arg;
    if (!(m->query%4)) ts_gpu.reset(m->cb,m->pool,m->query,4);
    ts_gpu.write(m->cb,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,m->pool,m->query);
}
static void ts_stamp(VkCommandBuffer cb,unsigned query) {
    if (!ts_gpu.queries) return;
    ts_mark m={cb,ts_gpu.queries,query};
    if (!vka_enc_call(ts_write,&m,sizeof m)) ts_write(&m);
}
static int ts_decode(const uint64_t t[4][2],uint64_t mask,double period,double us[3]) {
    double delta[3],total=0;
    for (int k=0;k<4;k++) if (!t[k][1]) return 0;
    for (int k=0;k<3;k++) {
        uint64_t ticks=(t[k+1][0]-t[k][0])&mask;
        // Accept a real counter wrap, reject backwards and ambiguous intervals.
        if (!ticks || ticks>mask/2) return 0;
        delta[k]=ticks*period/1000.;
        total+=delta[k];
    }
    if (!(total>0 && total<=1000000.)) return 0;
    memcpy(us,delta,sizeof delta);
    return 1;
}
static int ts_times(unsigned i,double us[3]) {
    uint64_t t[4][2];
    if (!ts_gpu.queries || ts_gpu.get(V.dev,ts_gpu.queries,4*i,4,sizeof t,t,sizeof t[0],
            VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WITH_AVAILABILITY_BIT)!=VK_SUCCESS) return 0;
    return ts_decode(t,ts_gpu.mask,V.props.limits.timestampPeriod,us);
}
static VkImageSubresourceRange ts_range={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
static int ts_image_new(ts_image *a,int large) {
    VkImageCreateInfo ci={VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,.format=VK_FORMAT_R16G16B16A16_SFLOAT,
        .extent={large?TS_X:TS_W,large?TS_Y:TS_H,1},.mipLevels=1,.arrayLayers=1,.samples=VK_SAMPLE_COUNT_1_BIT,
        .usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    VkImage image;
    if (vk.vkCreateImage(V.dev,&ci,NULL,&image)) return 0;
    a->image=image;
    VkMemoryRequirements mr;
    vk.vkGetImageMemoryRequirements(V.dev,a->image,&mr);
    VkMemoryAllocateInfo ai={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,.allocationSize=mr.size,
        .memoryTypeIndex=vka_mem_type(mr.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,0)};
    VkDeviceMemory mem;
    if (ai.memoryTypeIndex==UINT32_MAX || vk.vkAllocateMemory(V.dev,&ai,NULL,&mem)) return 0;
    a->mem=mem;
    if (vk.vkBindImageMemory(V.dev,a->image,a->mem,0)) return 0;
    VkImageViewCreateInfo vi={VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,.image=a->image,.viewType=VK_IMAGE_VIEW_TYPE_2D,
        .format=ci.format,.subresourceRange=ts_range};
    VkImageView view;
    if (vk.vkCreateImageView(V.dev,&vi,NULL,&view)) return 0;
    a->view=view;
    return 1;
}
static void ts_bind(int m,int pass) {
    int ids[3][6]={{TS_YCC,TS_YCC,TS_YCC,TS_YCC,TS_YCC,TS_M0+m},
        {TS_L1-m,TS_M0+m,TS_YCC,TS_M1-m,TS_CLIP,TS_L0+m},
        {TS_H1-m,TS_CLIP,TS_YCC,TS_YCC,TS_H0+m,TS_OUT}};
    VkDescriptorImageInfo im[6];
    VkDescriptorBufferInfo buf[2]={{tv_gpu.store.buf,tv_gpu.store.off,4ull*(TV_PLANES+2)*tv_gpu.pixels},
        {ts_gpu.store.buf,ts_gpu.store.off,TS_BUFFER}};
    VkWriteDescriptorSet wr[8];
    for (unsigned j=0;j<8;j++) {
        wr[j]=(VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=ts_gpu.set[m][pass],
            .dstBinding=j,.descriptorCount=1,.descriptorType=j<4?VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
                j<6?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_STORAGE_BUFFER};
        if (j<6) {
            im[j]=(VkDescriptorImageInfo){ts_gpu.sampler[pass==2 && j<2],ts_gpu.images[ids[pass][j]].view,VK_IMAGE_LAYOUT_GENERAL};
            wr[j].pImageInfo=&im[j];
        } else wr[j].pBufferInfo=&buf[j-6];
    }
    vk.vkUpdateDescriptorSets(V.dev,8,wr,0,NULL);
}
static int ts_init(void) {
    VkFormatProperties props;
    vk.vkGetPhysicalDeviceFormatProperties(V.pd,VK_FORMAT_R16G16B16A16_SFLOAT,&props);
    VkFormatFeatureFlags need=VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT|
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((props.optimalTilingFeatures&need)!=need) return 0;
    VkDescriptorSetLayoutBinding b[8];
    for (unsigned j=0;j<8;j++) b[j]=(VkDescriptorSetLayoutBinding){j,j<4?VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
        j<6?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL};
    VkDescriptorSetLayoutCreateInfo ds={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,.bindingCount=8,.pBindings=b};
    VkPushConstantRange range={VK_SHADER_STAGE_COMPUTE_BIT,0,128};
    VkPipelineLayoutCreateInfo pl={VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.setLayoutCount=1,
        .pSetLayouts=&ts_gpu.dsl,.pushConstantRangeCount=1,.pPushConstantRanges=&range};
    VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,24},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,12},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,12}};
    VkDescriptorPoolCreateInfo pool={VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,.maxSets=6,.poolSizeCount=3,.pPoolSizes=sizes};
    if (vk.vkCreateDescriptorSetLayout(V.dev,&ds,NULL,&ts_gpu.dsl) ||
        vk.vkCreatePipelineLayout(V.dev,&pl,NULL,&ts_gpu.layout) ||
        vk.vkCreateDescriptorPool(V.dev,&pool,NULL,&ts_gpu.pool)) return 0;
    const uint32_t *code[]={ts_convert_spv,ts_activate_spv,ts_upscale_spv};
    size_t bytes[]={sizeof ts_convert_spv,sizeof ts_activate_spv,sizeof ts_upscale_spv};
    for (int k=0;k<3;k++) {
        VkShaderModuleCreateInfo sm={VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=bytes[k],.pCode=code[k]};
        VkShaderModule mod;
        if (vk.vkCreateShaderModule(V.dev,&sm,NULL,&mod)) return 0;
        VkComputePipelineCreateInfo ci={VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=ts_gpu.layout,
            .stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=mod,.pName="main"}};
        VkResult rc=vk.vkCreateComputePipelines(V.dev,VK_NULL_HANDLE,1,&ci,NULL,&ts_gpu.pipe[k]);
        vk.vkDestroyShaderModule(V.dev,mod,NULL);
        if (rc) return 0;
    }
    for (int k=0;k<TS_END;k++) if (!ts_image_new(&ts_gpu.images[k],k>=TS_H0)) return 0;
    for (int m=0;m<2;m++) {
        VkSamplerCreateInfo si={VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,.magFilter=m,.minFilter=m,
            .addressModeU=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,.addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
        if (vk.vkCreateSampler(V.dev,&si,NULL,&ts_gpu.sampler[m])) return 0;
    }
    VkDescriptorSetAllocateInfo ai={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,.descriptorPool=ts_gpu.pool,
        .descriptorSetCount=1,.pSetLayouts=&ts_gpu.dsl};
    for (int m=0;m<2;m++) for (int k=0;k<3;k++) {
        if (vk.vkAllocateDescriptorSets(V.dev,&ai,&ts_gpu.set[m][k])) return 0;
        ts_bind(m,k);
    }
    ts_clock();
    return 1;
}
static void ts_release_images(void *unused);
static int ts_dispatch(VkCommandBuffer cb,unsigned i,const tv_push *pc,int reset) {
    if (ts_gpu.state<0) return 0;
    if (!ts_gpu.state) {
        if (!ts_init()) { ts_release_images(NULL); ts_gpu.state=-1; return 0; }
        ts_gpu.state=1;
        for (int j=0;j<TS_END;j++) vka_img_barrier(cb,ts_gpu.images[j].image,VK_IMAGE_ASPECT_COLOR_BIT,
            VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL);
        reset=1;
    }
    int m=i&1;
    if (reset) {
        VkClearColorValue zero={{0}};
        int prev[]={TS_M1-m,TS_L1-m,TS_H1-m};
        for (int j=0;j<3;j++) vk.vkCmdClearColorImage(cb,ts_gpu.images[prev[j]].image,VK_IMAGE_LAYOUT_GENERAL,&zero,1,&ts_range);
        vka_barrier(cb);
    }
    // Fixed m2 tuning. Previous minus current in render pixels; no guessed jitter.
    struct { float rs[2],rr[2],mv[2],kfov,rst; uint32_t z,field; float rejection,lo,slope; uint32_t rgb,pad[18]; }
        convert={{TS_W,TS_H},{1.f/TS_W,1.f/TS_H},{1.f/TS_W,1.f/TS_H},1,reset,pc->current,pc->field,.5f,.5f,1,
                 (i%TV_PLANES)*TS_N,{0}};
    struct { float values[14]; int32_t tm,tap; float tune[16]; }
        up={{TS_W,TS_H,TS_X,TS_Y,1.f/TS_W,1.f/TS_H,1.f/TS_X,1.f/TS_Y,0,0,(float)TS_X/TS_W,4,.3f,reset},
            1,1,{.1f,.05f,.03f,.30f,1.25f,2,1.f/6,1.25f,0,1,2,1,TS_RING+i*(TS_BYTES/4)+TS_GRID*2}};
    _Static_assert(TS_BUFFER/4 < (1<<24),"exact probe word index as float");
    _Static_assert(sizeof convert==128 && sizeof up==128,"SGSR2 push ABI");
    ts_stamp(cb,4*i);
    for (int k=0;k<3;k++) {
        vk.vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,ts_gpu.pipe[k]);
        vk.vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,ts_gpu.layout,0,1,&ts_gpu.set[m][k],0,NULL);
        vk.vkCmdPushConstants(cb,ts_gpu.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,128,k==2?(const void *)&up:(const void *)&convert);
        vk.vkCmdDispatch(cb,((k==2?TS_X:TS_W)+7)/8,((k==2?TS_Y:TS_H)+7)/8,1);
        vka_barrier(cb);
        ts_stamp(cb,4*i+k+1);
    }
    VkBufferImageCopy copy[TS_GRID];
    for (unsigned j=0;j<TS_GRID;j++) copy[j]=(VkBufferImageCopy){
        .bufferOffset=ts_gpu.store.off+4ull*TS_RING+i*TS_BYTES+j*8,
        .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},
        .imageOffset={(int)(j%16)*120+60,(int)(j/16)*120+60,0},.imageExtent={1,1,1}};
    vk.vkCmdCopyImageToBuffer(cb,ts_gpu.images[TS_OUT].image,VK_IMAGE_LAYOUT_GENERAL,ts_gpu.store.buf,TS_GRID,copy);
    VkMemoryBarrier host={VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_SHADER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vk.vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
    vka_barrier(cb);
    return 1;
}
// Only the replay thread registers retirement, after the final slot. Pending
// CPU readers only use the static spans and queries, never these images.
static void ts_release_images(void *unused) {
    (void)unused;
    for (int j=0;j<TS_END;j++) {
        ts_image *a=&ts_gpu.images[j];
        if (a->view) vk.vkDestroyImageView(V.dev,a->view,NULL);
        if (a->image) vk.vkDestroyImage(V.dev,a->image,NULL);
        if (a->mem) vk.vkFreeMemory(V.dev,a->mem,NULL);
        *a=(ts_image){0};
    }
}
