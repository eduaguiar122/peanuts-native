// Synthetic Vulkan test. Exercises the camera producer followed by the fork's
// unmodified Convert, Activate and Upscale. No game material or Android needed.
#include <vulkan/vulkan.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../gfx/vk_android/vka_temporal.h"
#define V(x) do { VkResult status=(x); if(status) {fprintf(stderr,"%s = %d\n",#x,status);exit(1);} } while(0)
#define K(t) .sType=VK_STRUCTURE_TYPE_##t
enum {W=48,H=27,X=64,Y=36,N=12,FRAMES=8,STRIDE=X*Y*8};
static VkDevice d;
static VkPhysicalDevice gpu;
static VkCommandBuffer cb;
static VkImage img[N];
static VkImageView view[N];
static VkDeviceMemory mem[N+3];
static VkSampler sampler[2];
static VkPipeline pipelines[4];
static VkPipelineLayout pl;
static VkDescriptorSetLayout layout;
static VkDescriptorPool pool;
static VkImageSubresourceRange range={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
static void allocate(int index, VkMemoryRequirements req,VkMemoryPropertyFlags need) {
    VkPhysicalDeviceMemoryProperties p;
    vkGetPhysicalDeviceMemoryProperties(gpu,&p);
    unsigned i=0;
    for (;i<p.memoryTypeCount;i++) if ((req.memoryTypeBits&(1u<<i)) && (p.memoryTypes[i].propertyFlags&need)==need) break;
    assert(i<p.memoryTypeCount);
    V(vkAllocateMemory(d,&(VkMemoryAllocateInfo){K(MEMORY_ALLOCATE_INFO),.allocationSize=req.size,.memoryTypeIndex=i},NULL,mem+index));
}
static void pipeline(int k,const char *name) {
    FILE *f=fopen(name,"rb"); assert(f);
    uint32_t code[65536]; size_t n=fread(code,1,sizeof code,f); fclose(f); assert(n<sizeof code);
    VkShaderModule mod;
    V(vkCreateShaderModule(d,&(VkShaderModuleCreateInfo){K(SHADER_MODULE_CREATE_INFO),.codeSize=n,.pCode=code},NULL,&mod));
    VkComputePipelineCreateInfo info={K(COMPUTE_PIPELINE_CREATE_INFO),.layout=pl,.stage={
        K(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=mod,.pName="main"}};
    V(vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&info,NULL,pipelines+k));
    vkDestroyShaderModule(d,mod,NULL);
}
static void barrier(void) {
    VkMemoryBarrier m={K(MEMORY_BARRIER),.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&m,0,NULL,0,NULL);
}
static void run(int k,const int ids[6],const void *pc) {
    VkDescriptorSet ds;
    V(vkAllocateDescriptorSets(d,&(VkDescriptorSetAllocateInfo){K(DESCRIPTOR_SET_ALLOCATE_INFO),.descriptorPool=pool,
        .descriptorSetCount=1,.pSetLayouts=&layout},&ds));
    VkWriteDescriptorSet writes[6]; VkDescriptorImageInfo infos[6];
    for(int i=0;i<6;i++) {
        infos[i]=(VkDescriptorImageInfo){sampler[k==3 && i<2],view[ids[i]],VK_IMAGE_LAYOUT_GENERAL};
        writes[i]=(VkWriteDescriptorSet){K(WRITE_DESCRIPTOR_SET),.dstSet=ds,.dstBinding=i,.descriptorCount=1,
            .descriptorType=i<4?VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,.pImageInfo=infos+i};
    }
    vkUpdateDescriptorSets(d,6,writes,0,NULL);
    vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pipelines[k]);
    vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pl,0,1,&ds,0,NULL);
    vkCmdPushConstants(cb,pl,VK_SHADER_STAGE_COMPUTE_BIT,0,128,pc);
    vkCmdDispatch(cb,((k==3?X:W)+7)/8,((k==3?Y:H)+7)/8,1);
    barrier();
}
#include "test_motion.inc"
#include "test_sgsr.inc"
int main(void) {
    VkInstance inst; V(vkCreateInstance(&(VkInstanceCreateInfo){K(INSTANCE_CREATE_INFO)},NULL,&inst));
    uint32_t n=1; VkResult e=vkEnumeratePhysicalDevices(inst,&n,&gpu); assert(n && (e==VK_SUCCESS || e==VK_INCOMPLETE));
    VkPhysicalDeviceProperties props; vkGetPhysicalDeviceProperties(gpu,&props); puts(props.deviceName);
    uint32_t qn=0; vkGetPhysicalDeviceQueueFamilyProperties(gpu,&qn,NULL);
    VkQueueFamilyProperties *qs=calloc(qn,sizeof *qs); vkGetPhysicalDeviceQueueFamilyProperties(gpu,&qn,qs);
    uint32_t qi=0; while(qi<qn && !(qs[qi].queueFlags&VK_QUEUE_COMPUTE_BIT)) qi++;
    free(qs); assert(qi<qn);
    float priority=1;
    VkDeviceQueueCreateInfo q={K(DEVICE_QUEUE_CREATE_INFO),.queueFamilyIndex=qi,.queueCount=1,.pQueuePriorities=&priority};
    V(vkCreateDevice(gpu,&(VkDeviceCreateInfo){K(DEVICE_CREATE_INFO),.queueCreateInfoCount=1,.pQueueCreateInfos=&q},NULL,&d));
    VkQueue queue; vkGetDeviceQueue(d,qi,0,&queue);
    VkCommandPool cmd;
    V(vkCreateCommandPool(d,&(VkCommandPoolCreateInfo){K(COMMAND_POOL_CREATE_INFO),.queueFamilyIndex=qi},NULL,&cmd));
    V(vkAllocateCommandBuffers(d,&(VkCommandBufferAllocateInfo){K(COMMAND_BUFFER_ALLOCATE_INFO),.commandPool=cmd,.commandBufferCount=1},&cb));
    V(vkBeginCommandBuffer(cb,&(VkCommandBufferBeginInfo){K(COMMAND_BUFFER_BEGIN_INFO)}));
    VkMemoryRequirements req; VkBuffer buffer;
    V(vkCreateBuffer(d,&(VkBufferCreateInfo){K(BUFFER_CREATE_INFO),.size=FRAMES*4*STRIDE,
        .usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT},NULL,&buffer));
    vkGetBufferMemoryRequirements(d,buffer,&req);
    allocate(N,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    V(vkBindBufferMemory(d,buffer,mem[N],0));
    void *mapped; V(vkMapMemory(d,mem[N],0,VK_WHOLE_SIZE,0,&mapped));
    for (int i=0;i<N;i++) {
        VkFormat fmt=VK_FORMAT_R16G16B16A16_SFLOAT;
        VkExtent3D ext=i<9?(VkExtent3D){W,H,1}:(VkExtent3D){X,Y,1};
        V(vkCreateImage(d,&(VkImageCreateInfo){K(IMAGE_CREATE_INFO),.imageType=VK_IMAGE_TYPE_2D,.format=fmt,.extent=ext,
            .mipLevels=1,.arrayLayers=1,.samples=VK_SAMPLE_COUNT_1_BIT,.usage=VK_IMAGE_USAGE_SAMPLED_BIT|
            VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT},NULL,img+i));
        vkGetImageMemoryRequirements(d,img[i],&req); allocate(i,req,0); V(vkBindImageMemory(d,img[i],mem[i],0));
        V(vkCreateImageView(d,&(VkImageViewCreateInfo){K(IMAGE_VIEW_CREATE_INFO),.image=img[i],.viewType=VK_IMAGE_VIEW_TYPE_2D,
            .format=fmt,.subresourceRange=range},NULL,view+i));
        VkImageMemoryBarrier b={K(IMAGE_MEMORY_BARRIER),.newLayout=VK_IMAGE_LAYOUT_GENERAL,.image=img[i],.subresourceRange=range,
            .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT};
        vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,NULL,0,NULL,1,&b);
        VkClearColorValue clear={{i==0?.5f:0,0,0,0}};
        vkCmdClearColorImage(cb,img[i],VK_IMAGE_LAYOUT_GENERAL,&clear,1,&range);
    }
    barrier();
    for (int i=0;i<2;i++) V(vkCreateSampler(d,&(VkSamplerCreateInfo){K(SAMPLER_CREATE_INFO),.magFilter=i,.minFilter=i,
        .addressModeU=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,.addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE},NULL,sampler+i));
    VkDescriptorSetLayoutBinding bs[6];
    for(int i=0;i<6;i++) bs[i]=(VkDescriptorSetLayoutBinding){i,i<4?VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL};
    V(vkCreateDescriptorSetLayout(d,&(VkDescriptorSetLayoutCreateInfo){K(DESCRIPTOR_SET_LAYOUT_CREATE_INFO),.bindingCount=6,.pBindings=bs},NULL,&layout));
    VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,16*FRAMES},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,8*FRAMES}};
    V(vkCreateDescriptorPool(d,&(VkDescriptorPoolCreateInfo){K(DESCRIPTOR_POOL_CREATE_INFO),.maxSets=4*FRAMES,.poolSizeCount=2,.pPoolSizes=sizes},NULL,&pool));
    VkPushConstantRange push={VK_SHADER_STAGE_COMPUTE_BIT,0,128};
    V(vkCreatePipelineLayout(d,&(VkPipelineLayoutCreateInfo){K(PIPELINE_LAYOUT_CREATE_INFO),.setLayoutCount=1,.pSetLayouts=&layout,
        .pushConstantRangeCount=1,.pPushConstantRanges=&push},NULL,&pl));
    pipeline(0,"camera_motion.comp.spv"); pipeline(1,"gsr2_convert.comp.spv");
    pipeline(2,"gsr2_activate.comp.spv"); pipeline(3,"gsr2_upscale.comp.spv");
    const int delta[FRAMES][2]={{0,0},{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,-1},{0,0}};
    int use_field=getenv("TD_USE_FIELD")!=NULL;
    if (use_field) {
        V.dev=d; V.props=props;
        assert(tv_create(TV_W,TV_H));
    }
    int ox=0,oy=0;
    for (int i=0;i<FRAMES;i++) {
        float j[2]; vt_halton(i,8,j); int b=i%2;
        ox+=delta[i][0]; oy+=delta[i][1];
        _Float16 *color=(_Float16*)((char*)mapped+i*4*STRIDE);
        for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
            int t=(y*W+x)*4;
            color[t]=.5f+(x+.5f+ox-j[0])/W; color[t+1]=.5f+(y+.5f+oy-j[1])/H; color[t+2]=.5f; color[t+3]=1;
        }
        VkBufferImageCopy copy={.bufferOffset=i*4*STRIDE,.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={W,H,1}};
        vkCmdCopyBufferToImage(cb,buffer,img[1],VK_IMAGE_LAYOUT_GENERAL,1,&copy); barrier();
        struct {float tr[16];int32_t size[2];float jitter[2],pad[12];} pc={
            {1,0,0,2.f*delta[i][0]/W,0,1,0,2.f*delta[i][1]/H,0,0,1,0,0,0,0,1},{W,H},{j[0],j[1]},{0}};
        if (!use_field) run(0,(int[]){0,0,0,0,2,2},&pc);
        else {
            // Bind the producer's actual RGBA16F field as the GSR2 velocity input.
            unsigned n=tv_gpu.pixels;
            tv_push args={.w=W,.h=H,.previous=n,.field=TV_PLANES*n,.sample_base=(TV_PLANES+2)*n+255*TV_SAMPLE_WORDS};
            memcpy(args.row,pc.tr,sizeof args.row);
            tv_dispatch(cb,&args); barrier();
            VkBufferImageCopy mv={.bufferOffset=tv_gpu.store.off+4ull*args.field,
                .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={W,H,1}};
            vkCmdCopyBufferToImage(cb,tv_gpu.store.buf,img[2],VK_IMAGE_LAYOUT_GENERAL,1,&mv); barrier();
        }
        float conv[32]={W,H,1.f/W,1.f/H,1.f/W,1.f/H,1,i==0,0,0,.5f,.5f,1};
        run(1,(int[]){0,1,2,0,3,4+b},conv);
        run(2,(int[]){8-b,4+b,3,5-b,6,7+b},conv);
        float up[32]={W,H,X,Y,1.f/W,1.f/H,1.f/X,1.f/Y,j[0],j[1],(float)X/W,5.62f,.3f,i==0,0,0,.1f,.05f,.03f,.12f,1.25f,2,1.f/6,-1,0,.5f,2,1};
        int32_t tap=1; memcpy(up+14,&tap,4); memcpy(up+15,&tap,4);
        run(3,(int[]){10-b,6,3,3,9+b,11},up);
        for(int s=1;s<=3;s++) {
            copy.bufferOffset=(i*4+s)*STRIDE;
            if(s==3) copy.imageExtent=(VkExtent3D){X,Y,1};
            vkCmdCopyImageToBuffer(cb,img[s==1?2:s==2?4+b:11],VK_IMAGE_LAYOUT_GENERAL,buffer,1,&copy);
        }
        barrier();
    }
    VkMemoryBarrier host={K(MEMORY_BARRIER),.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
    motion_record();
    if (use_field) sgsr_record(qi);
    V(vkEndCommandBuffer(cb));
    V(vkQueueSubmit(queue,1,&(VkSubmitInfo){K(SUBMIT_INFO),.commandBufferCount=1,.pCommandBuffers=&cb},VK_NULL_HANDLE));
    V(vkQueueWaitIdle(queue));
    if (use_field) sgsr_check();
    motion_check();
    // Optional RGBA16F output for reproducibility on the same driver/compiler.
    const char *dump=getenv("TEMPORAL_TEST_OUTPUT");
    FILE *raw=dump?fopen(dump,"wb"):NULL;
    if(dump && !raw) return 1;
    for(int i=0;i<FRAMES;i++) {
        uint16_t *v=(uint16_t*)((char*)mapped+(4*i+1)*STRIDE);
        if(raw && fwrite(v+STRIDE,1,STRIDE,raw)!=STRIDE) return 1;
        int center=(H/2*W+W/2)*4;
        for(int k=0;k<2;k++) {
            float mv=vt_half(v[center+k]),ndc=vt_half(v[STRIDE/2+center+k]);
            assert(fabsf(mv-delta[i][k])<.002f && fabsf(ndc+2.f*mv/(k?H:W))<.0002f);
        }
        float lo=1,hi=0;
        for(int t=0;t<X*Y;t++) for(int k=0;k<3;k++) {
            float x=vt_half(v[STRIDE+4*t+k]);
            assert(x>=0 && x<=1);
            if(k==0) {lo=fminf(lo,x);hi=fmaxf(hi,x);}
        }
        assert(hi-lo>.1f);
        printf("frame %d motion %d,%d range %.4f..%.4f OK\n",i,delta[i][0],delta[i][1],lo,hi);
    }
    if(raw && fclose(raw)) return 1;
    vkUnmapMemory(d,mem[N]); vkDestroyCommandPool(d,cmd,NULL); vkDestroyDescriptorPool(d,pool,NULL);
    for(int i=0;i<4;i++) vkDestroyPipeline(d,pipelines[i],NULL);
    vkDestroyPipelineLayout(d,pl,NULL); vkDestroyDescriptorSetLayout(d,layout,NULL);
    for(int i=0;i<2;i++) vkDestroySampler(d,sampler[i],NULL);
    for(int i=0;i<N;i++) {vkDestroyImageView(d,view[i],NULL);vkDestroyImage(d,img[i],NULL);vkFreeMemory(d,mem[i],NULL);}
    vkDestroyBuffer(d,buffer,NULL);vkFreeMemory(d,mem[N],NULL);vkDestroyDevice(d,NULL);vkDestroyInstance(inst,NULL);
    return 0;
}
