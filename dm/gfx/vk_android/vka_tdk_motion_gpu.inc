// Only the TDK path creates this pipeline. One immutable descriptor covers six
// GPU-ordered depth planes, the scratch field and per-frame completion samples.
#include "tdk_motion_spv.h"
enum { TV_PLANES=6 };
#include "tdk_witness.h"
typedef struct {
    float row[16];
    uint32_t w,h,current,previous,field,sample_base,stamp,flip_y;
} tv_push;
static struct {
    int state;
    VkDescriptorSetLayout dsl;
    VkPipelineLayout layout;
    VkDescriptorPool pool;
    VkDescriptorSet set;
    VkPipeline pipe;
    vka_span store;
    unsigned pixels;
} tv_gpu;

static int tv_create(unsigned w,unsigned h) {
    if (tv_gpu.state) return tv_gpu.state>0 && w*h<=tv_gpu.pixels;
    tv_gpu.state=-1;
    // A dynamic-resolution scene can start below the nominal render size.
    unsigned n=w*h<1440u*810u?1440u*810u:w*h;
    n=(n+63u)&~63u;
    VkDeviceSize size=4ull*((TV_PLANES+2)*n+TD_COUNT*TV_SAMPLE_WORDS);
    if (size>V.props.limits.maxStorageBufferRange || !vka_static(size,V.props.limits.minStorageBufferOffsetAlignment,&tv_gpu.store)) return 0;
    tv_gpu.pixels=n;
    VkDescriptorSetLayoutBinding b={0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL};
    VkDescriptorSetLayoutCreateInfo ds={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,.bindingCount=1,.pBindings=&b};
    VkPushConstantRange range={VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(tv_push)};
    VkPipelineLayoutCreateInfo pl={VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.setLayoutCount=1,
        .pSetLayouts=&tv_gpu.dsl,.pushConstantRangeCount=1,.pPushConstantRanges=&range};
    VkShaderModuleCreateInfo sm={VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=sizeof tdk_motion_spv,.pCode=tdk_motion_spv};
    VkShaderModule module;
    if (vk.vkCreateDescriptorSetLayout(V.dev,&ds,NULL,&tv_gpu.dsl) ||
        vk.vkCreatePipelineLayout(V.dev,&pl,NULL,&tv_gpu.layout) ||
        vk.vkCreateShaderModule(V.dev,&sm,NULL,&module)) return 0;
    VkComputePipelineCreateInfo ci={VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=tv_gpu.layout,
        .stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=module,.pName="main"}};
    VkResult rc=vk.vkCreateComputePipelines(V.dev,VK_NULL_HANDLE,1,&ci,NULL,&tv_gpu.pipe);
    vk.vkDestroyShaderModule(V.dev,module,NULL);
    if (rc) return 0;
    VkDescriptorPoolSize pool_size={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};
    VkDescriptorPoolCreateInfo pi={VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,.maxSets=1,.poolSizeCount=1,.pPoolSizes=&pool_size};
    if (vk.vkCreateDescriptorPool(V.dev,&pi,NULL,&tv_gpu.pool)) return 0;
    VkDescriptorSetAllocateInfo ai={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,.descriptorPool=tv_gpu.pool,
        .descriptorSetCount=1,.pSetLayouts=&tv_gpu.dsl};
    if (vk.vkAllocateDescriptorSets(V.dev,&ai,&tv_gpu.set)) return 0;
    VkDescriptorBufferInfo bi={tv_gpu.store.buf,tv_gpu.store.off,size};
    VkWriteDescriptorSet write={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=tv_gpu.set,
        .descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=&bi};
    vk.vkUpdateDescriptorSets(V.dev,1,&write,0,NULL);
    tv_gpu.state=1;
    return 1;
}
static void tv_dispatch(VkCommandBuffer cb,const tv_push *pc) {
    vk.vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,tv_gpu.pipe);
    vk.vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,tv_gpu.layout,0,1,&tv_gpu.set,0,NULL);
    vk.vkCmdPushConstants(cb,tv_gpu.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof *pc,pc);
    vk.vkCmdDispatch(cb,(pc->w+7)/8,(pc->h+7)/8,1);
}
