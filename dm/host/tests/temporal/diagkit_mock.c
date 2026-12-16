// Synthetic replay and delayed completion fixture. No application data.
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <assert.h>
#include <stdatomic.h>
#include <pthread.h>
#include <vulkan/vulkan.h>
#include "vka_resscale.h"
#define VKA_NSTAGE 8
#define VLOG(...) do {printf("[dm] [vk] ");printf(__VA_ARGS__);puts("");}while(0)
#define VRED_ONCE(...) abort()
enum {VKA_R_TEX=1,VKA_R_BUF=2,VKA_R_IMG=3,DMSH_VK_BF_RW=1,DMSH_VK_BF_ATOMIC=2};
typedef struct {VkImage img; struct{VkFormat vk;}f;struct{unsigned width,height;}d;unsigned samples,depth,base,lvk,vbind,gl_ahb,layers,usage,cflags,aspect,w,h;uint64_t serial; unsigned pose_generation;int par,rs;} vka_img;
typedef struct {uint64_t key;}vka_shader;
typedef struct {unsigned what,desc,binding,flags;uint64_t addr,size;int tid; unsigned elem;}vka_res;
typedef struct {uint64_t serial;unsigned w,h,format;}vka_rs_input;
typedef struct {uint64_t serial; uint32_t generation,storage,format,aspect,mip,levels,layer,layers,w,h;}vka_tdk_view;
static int vka_tex_tdk_view(int id,VkImageView view,vka_tdk_view *x) {
    if (id==21 && view==(VkImageView)4) {
        *x=(vka_tdk_view){21,91,122,122,1,0,1,0,1,1440,810};
        return 1;
    }
    if (id==22 && view==(VkImageView)4) {
        *x=(vka_tdk_view){22,92,37,43,1,0,1,0,1,1920,1080};
        return 1;
    }
    if (id!=12 || view!=(VkImageView)4) return 0;
    *x=(vka_tdk_view){12,77,37,43,1,0,1,0,1,1440,810};
    return 1;
}
typedef struct {struct {struct {uint64_t addr,size;}ubo[1][16];}b;int rast_discard,has_vp; uint8_t vp_sw[1][4];struct{int dt,dw,df;}ds;struct{int blend_en;}color;float vp[1][4],dr[2];struct{uint64_t address;}vbuf[1];}vka_dstate;
typedef struct {int count,ind;}p_draw;
typedef struct {int count,ind,instances;uint64_t ibuf;int itype,base_vertex,base_instance;}p_draw_idx;
typedef struct {int x,y,z,ind;}p_dispatch;
typedef struct {VkBuffer buf;uint8_t *ptr;VkDeviceSize off;}vka_span;
static struct {int n[8];vka_res r[8][4];}g_wk;
static struct {int sf,swrite,on,df,dnl,c_dc,cnl[8],dwrote,ncolor,c_load;vka_img *catt[8];VkRect2D area;VkFormat cf[8];}R;
static struct {struct {int n;} q;} UB;
static vkrs_window rs_window;
static unsigned rs_passes,rs_compute,vka_rs_q=48,rs_scene_depth;
static VkCommandBuffer g_cb;
static int vka_origin_ll(void){return 0;}
static int cpu_read(uint64_t a,void *p,size_t n){memcpy(p,(void*)(uintptr_t)a,n);return 1;}
static int pending;
static int vka_tex_gw_overlay(uint64_t a,size_t n,void *p){return !pending;}
static void ub_apply(uint64_t a,void *p,size_t n){}
static int vka_tex_rs_input(int i,vka_rs_input *x){*x=(vka_rs_input){i,1440,810,37};return 1;}
static uint8_t stage[26000000];
static int vka_static(size_t n,int al,vka_span *s){static unsigned used; assert(n+used<=sizeof stage);*s=(vka_span){(VkBuffer)1,stage+used,used}; used+=n;return 1;}
static void vka_barrier(VkCommandBuffer cb){}
static unsigned calls;
static void copy(VkCommandBuffer cb,VkImage im,VkImageLayout l,VkBuffer b,uint32_t n,VkBufferImageCopy *rg){
#ifdef TD_TEST_MOTION
    if (n==1) {
        assert(rg->imageExtent.width==1440 && rg->imageExtent.height==810);
        return;
    }
#endif
    assert(n==45 && l==VK_IMAGE_LAYOUT_GENERAL);
    for (int i=0;i<45;i++) {
        assert(rg[i].imageOffset.x>=0 && rg[i].imageOffset.x<1920 && rg[i].imageOffset.y<1080);
        assert(rg[i].bufferOffset+4<=sizeof stage && rg[i].bufferOffset%4==0);
        unsigned nbytes=rg[i].imageExtent.width*rg[i].imageExtent.height*4;
        assert(rg[i].bufferOffset+nbytes<=sizeof stage);
        memset(stage+rg[i].bufferOffset,128,nbytes);
    }
    calls++;
}

#define NVN_DEPTH_FUNC_GEQUAL 7
static vka_span g_zero;
static struct {unsigned n; VkWriteDescriptorSet w[2]; uint64_t ad[2];}g_w;
static void cp(VkCommandBuffer cb,VkBuffer b,VkBuffer dst,unsigned n,VkBufferCopy *rg){
 assert(rg->size==64 && n==1); memcpy(stage+rg->dstOffset,(void*)(uintptr_t)b,rg->size);
}
static void barrier_stub(VkCommandBuffer cb,...){}
static struct {typeof(&copy) vkCmdCopyImageToBuffer;typeof(&cp) vkCmdCopyBuffer;
    typeof(&barrier_stub) vkCmdPipelineBarrier;}vk={copy,cp,barrier_stub};

static unsigned nc;
static struct{void(*cb)(void*);void *arg;}cmd[72];
static void vka_after(uint64_t f,void(*fn)(void*),void*a){assert(nc<72);cmd[nc++]=(typeof(cmd[0])){fn,a};}
#include "vka_temporal.inc"
#define NVN_DEPTH_FUNC_GREATER 5
#define NVN_DEPTH_FUNC_LEQUAL 4
#define NVN_DEPTH_FUNC_LESS 2
static struct {VkPhysicalDeviceProperties props;} V;
#define NVN_DEPTH_FUNC_EQUAL 3
static int td_active, trigger, td_zwrite;
static uint64_t frame;
#define VKA_ENV(key,fallback) trigger
static uint64_t vka_temporal_frame(void) {return frame;}
#ifdef TD_TEST_MOTION
#include "tdk_witness.h"
enum { TV_PLANES=6 };
typedef struct {float row[16]; unsigned w,h,current,previous,field,sample_base,stamp,flip_y;} tv_push;
static struct {unsigned pixels; vka_span store;} tv_gpu;
static int vka_depth_zero(void){return 1;}
static void tv_invalidate_push(void){}
static int tv_create(unsigned w,unsigned h) {
    static uint32_t scratch[8*1440*810+256*TV_SAMPLE_WORDS];
    tv_gpu.store.ptr=(uint8_t*)scratch;
    tv_gpu.pixels=w*h;
    return 1;
}
// Mock only the shader. Production slot selection, validation and export
// code run against a stationary camera and a flat 24-bit depth surface.
static void tv_dispatch(VkCommandBuffer cb,const tv_push *pc) {
    unsigned i=(pc->stamp>>10)&255u,n=tv_gpu.pixels;
    assert(pc->current==i%6*n && pc->previous==(i-1)%6*n && pc->field==6*n);
    assert(pc->sample_base==8*n+i*TV_SAMPLE_WORDS);
    uint32_t *out=(uint32_t*)tv_gpu.store.ptr+pc->sample_base;
    for (unsigned y=16;y<pc->h;y+=32) for (unsigned x=16;x<pc->w;x+=32) {
        unsigned k=4*((y>>5)*64+(x>>5));
        out[k+2]=0x3f000000u;
        out[k+3]=pc->stamp|3u|(3u<<3)|(3u<<6);
        if (y%160==16 && x%160==16) {
            unsigned j=TV_GRID_WORDS+8*(y/160*12+x/160);
            out[j]=y*pc->w+x;
            for (unsigned a=1;a<=4;a++) out[j+a]=0x800000;
            out[j+6]=0x42003c00;
            out[j+7]=pc->stamp;
        }
    }
}
#endif
#include "vka_diagkit.inc"
#ifdef TD_TEST_MOTION
#include "test_sgsr_chain.inc"
#endif
int main(int argc, char **argv){
#ifdef TD_TEST_MOTION
    test_sgsr_chain();
#endif
    for (unsigned j=1;j<=4;j++) assert(td_phase(j)==j && td_phase(10+j)==j);
    assert(!td_phase(0) && td_phase(10)>4 && td_phase(15)>4);
    td_window window={0};
    assert(td_next(&window,1,1));
    for(unsigned i=1;i<=TD_FRAMES;i++) {
        assert(td_next(&window,i+1,2) && window.phase==1 && window.step==i);
        assert(!td_next(&window,i+1,2));
    }
    assert(td_next(&window,TD_FRAMES+2,2) && window.phase==2 && window.step==0);
    // A portrait depth-only pass (a shadow map) must never outrank the scene
    // prepass: with 150 draws against 30 the two used to tie at 550.
    td_pass shadow={1024,2048,124,0,150},scene={1440,810,129,0,30};
    assert(!td_score(shadow) && td_score(scene)==550);
    assert(!td_score((td_pass){2048,2048,124,0,150}) && td_score((td_pass){4096,1024,124,0,6})>0);
    int negative=argc>1 && !strcmp(argv[1],"negative");
    vka_img a={.img=(VkImage)1,.serial=12,.d={1440,810},.samples=1,.depth=1,.layers=1,.usage=1,.aspect=1,.w=1440,.h=810,.f={37}};
    vka_img *images[9]={&a};uint32_t zeros[9]={0};
    vka_shader vs={11},fs={12},*sh[8]={&vs,&fs}; vka_dstate d={0};
    p_draw_idx di={.count=90,.ibuf=4};
    float m[]={1,0,0,1, 0,16.f/9,0,0, 0,0,-.000304855f,64.0195f, 0,0,1,0};
    float alternate[16]; memcpy(alternate,m,sizeof m);
    g_wk.n[0]=g_wk.n[1]=1;
    g_wk.r[0][0]=(vka_res){2,6,4,0,(uintptr_t)m,sizeof m};
    g_wk.r[1][0]=(vka_res){.what=1,.tid=12};
    R.on=R.ncolor=R.cnl[0]=1;R.catt[0]=&a;
    rs_window.shots=1;
    vka_img depth=a;depth.serial=88;depth.f.vk=VK_FORMAT_D24_UNORM_S8_UINT; depth.pose_generation=6;depth.aspect=6;
    VkDescriptorBufferInfo info={(VkBuffer)m,0,64};
    d.b.ubo[0][3].addr=(uintptr_t)m;d.b.ubo[0][3].size=sizeof m;
    VkDescriptorImageInfo img={.imageView=(VkImageView)4};
    g_w.w[1]=(VkWriteDescriptorSet){.dstBinding=5,.descriptorType=2,.pImageInfo=&img};
    g_wk.r[1][0].binding=5;g_wk.r[1][0].desc=2;
    g_wk.n[5]=1;g_wk.r[5][0]=g_wk.r[1][0];
    vka_shader cs={23}; sh[5]=&cs;
    g_w.n=2;g_w.ad[0]=(uintptr_t)m;g_w.w[0]=(VkWriteDescriptorSet){.dstBinding=4,.descriptorType=6,.pBufferInfo=&info};
    d.ds.dt=1;d.ds.df=7; d.has_vp=d.ds.dw=R.dnl=R.sf=R.dwrote=1;d.vp[0][2]=1440;d.vp[0][3]=810;d.dr[1]=1;


    di.instances=1; a.pose_generation=77; R.cf[0]=VK_FORMAT_R8G8B8A8_UNORM;
    R.area.extent=(VkExtent2D){1440,810};
    assert(!td_tick()); frame++;
    for (trigger=1;trigger<=4;trigger++) {
        for (int k=0;k<=TD_FRAMES+1;k++,frame++) {
            R.ncolor=0; R.df=129; images[0]=NULL; images[8]=&depth;
            d.vp_sw[0][1]=negative && trigger==1;
            pending=k%2;
            if(trigger==3 && k==20) depth.pose_generation++;
            if(trigger==4 && k==16) depth.samples=4;
            else depth.samples=1;
            td_begin(images,zeros,zeros);
            if (!td_active) {
                assert(k==TD_FRAMES+1);
                while(nc){--nc;cmd[nc].cb(cmd[nc].arg);}
#ifdef TD_TEST_MOTION
                while(tv_next<td_sent) { unsigned before=tv_next; tv_pump(); assert(tv_next>before); }
                tv_commit(frame*2,1);
                while(nc){--nc;cmd[nc].cb(cmd[nc].arg);}
#endif
                continue;
            }
            vs.key=11;
            // A sparse scene sorts another object's shader first in some
            // frames: the profile's shader still draws in the same pass.
            int other=trigger==3 && k%5==2;
            for(int j=0;j<10;j++) {
                alternate[3]=trigger==2?2.f:1.f;
                info.buffer=(VkBuffer)(j?alternate:m);
                vs.key=other && !j ? 13 : 11; di.ibuf=4+j;
                td_draw(&d,sh,NULL,&di);
            }
            info.buffer=(VkBuffer)m;
            td_zwrite=1; td_end();
            vka_diagkit_commit(frame*2,1);
            assert(td_sent==td_sealed);
            R.ncolor=2;R.catt[1]=&a;images[0]=&a;
            vs.key=negative && trigger==1 ? 11 : 12; d.ds.df=NVN_DEPTH_FUNC_EQUAL;
            if(negative && trigger==2 && k==5) depth.pose_generation++;
            td_begin(images,zeros,zeros); td_zwrite=1; td_draw(&d,sh,NULL,&di); td_end();
            // Eight stencil-only passes must not consume eight depth planes.
            R.ncolor=0; images[0]=NULL; d.ds.df=7; d.ds.dw=0;
            for (int z=0;z<8;z++) {
                td_begin(images,zeros,zeros); td_draw(&d,sh,NULL,&di); td_end();
            }
            if(negative && trigger==3 && k==5) {
                td_begin(images,zeros,zeros); td_zwrite=1;td_end();
            }
            if(negative && trigger==4 && k==8) {
                for(int z=0;z<8;z++) {
                    td_begin(images,zeros,zeros); td_zwrite=1;td_end();
                    td_begin(images,zeros,zeros); td_end();
                }
                td_snapshot *saved=&td_queue[td_used-1];
                assert(saved->planes==10 && saved->pass==26 && saved->anchor_pass==3);
                assert(saved->depth_off!=TD_ANCHOR);
                // Make a single center newly visible after eight ring wraps.
                memset(saved->job.data+TD_ANCHOR+40*4,0,4);
            }
            d.ds.dw=1; R.ncolor=1; R.df=0;images[0]=&a;images[8]=NULL;
            d.color.blend_en=1;
            td_begin(images,zeros,zeros);td_draw(&d,sh,NULL,&di);td_end();
            d.color.blend_en=0;
#ifdef TD_TEST_MOTION
            for(int retry=0;retry<4;retry++) tv_pump();
#endif
            td_cs(sh[5]);vka_diagkit_commit(frame*2+1,!(negative && trigger==4 && k==5));
            if(k%3==0 || k==TD_FRAMES) while(nc){--nc;cmd[nc].cb(cmd[nc].arg);}
        }
    }
    assert(td_used==255 && tc_used==24 && !nc);
#ifdef TD_TEST_MOTION
    assert(tv_next==td_sent && tv_sent==tv_queued);
    if (!negative) {
        assert(tv_queued==249);
        tv_push unused; unsigned common=0;
        assert(!strcmp(tv_prepare(1,&unused,&common),"expired"));
        common=0;
        td_queue[1].gpu_count=1;
        assert(!strcmp(tv_prepare(1,&unused,&common),"gpu_sources"));
        td_queue[1].gpu_count=2;
    }
#endif
    if (negative) {
        unsigned failed=0, stale=0, discontinuity=0;
        for(unsigned i=0;i<td_used;i++){
            td_snapshot *s=&td_queue[i];
            if(s->job.v.shot==1) assert(!s->flip_y && !s->job.valid && s->job.voters==1);
            if(s->failed) {assert(!td_ready[i]); failed++;}
            stale+=s->last_write>s->pass;
            discontinuity+=s->discontinuity;
        }
        assert(failed==1 && stale==1 && discontinuity==1);
        return 0;
    }
    for(unsigned i=0;i<td_used;i++){
        td_snapshot *s=&td_queue[i];
        int other=s->job.v.shot==3 && s->job.v.frame%5==0;
        assert(td_queue[i].mask[0]==8 && td_queue[i].seen[0]==(other?9:10));
        assert(s->flip_y && s->motion_pass==3 && s->confirmed==(s->job.v.frame%2==1));
        assert(s->job.n==2 && s->first==1 && s->last_write==2 && s->pass==3 && s->planes==2);
        assert(s->at_pass[1]==2 && s->submission[0]+1==s->submission[1] && s->depth_submit==s->submission[1]);
        assert(s->gpu_count==2);
        assert(td_ready[i] && td_queue[i].job.valid && td_queue[i].job.voters==2);
        for(unsigned j=0;j<TD_UB;j++) assert(!td_queue[i].job.data[j]);
    }
    assert(td_zclass(0,0)==TD_CLEAR && td_zclass(0,1)==TD_APPEARED && td_zclass(1,0)==TD_GONE);
    assert(td_zclass(1,0xff000001u)==TD_EQUAL);
    assert(td_zclass(100000,98833)==TD_SMALL && td_zclass(100000,98832)==TD_FARTHER);
    assert(td_zclass(98832,100000)==TD_NEARER && td_zclass(1,0xffffffu)==TD_NEARER);
    float patch[81],err;
    for (int j=0;j<81;j++) patch[j]=.5f;
    assert(td_check(patch,0,0,.5f,&err)==TD_AGREE);
    assert(td_check(patch,0,0,.3f,&err)==TD_MISMATCH);
    assert(td_check(patch,-6,0,.5f,&err)==TD_OUTSIDE);
    patch[40]=.8f;assert(td_check(patch,0,0,.5f,&err)==TD_EDGE);
    patch[40]=0;assert(td_check(patch,0,0,.5f,&err)==TD_UNDEFINED);
    return 0;
}
