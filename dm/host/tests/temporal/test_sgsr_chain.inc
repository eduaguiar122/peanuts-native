// Replay the two sampled views and a later HUD-like blend, independently
// of the Vulkan test that executes the actual shaders.
enum { TS_W=1440,TS_H=810,TS_X=1920,TS_Y=1080,TS_N=TS_W*TS_H,TS_GRID=144,TS_RING=6*TS_N,TS_BYTES=TS_GRID*8 };
static struct {vka_span store;} ts_gpu;
static int ts_dispatch(VkCommandBuffer cb,unsigned i,const tv_push *pc,int reset){return 1;}
static int ts_times(unsigned i,double *t){return 0;}
#include "vka_tdk_sgsr.inc"
static void test_sgsr_chain(void) {
    td_used=2; td.sent=1; tdw.step=2; tdw.frame=55;
    td_snapshot *s=&td_queue[1];
    s->motion_pass=13; s->last_write=30;
    s->job.v=(vt_view){.frame=55,.w=1440,.h=810};
    R.ncolor=R.cnl[0]=1;
    ts_gpu.store.buf=(VkBuffer)1;
    td.draws=1; td.serial=21; td.generation=91; td.passes=46;
    R.area.extent=(VkExtent2D){1440,810};
    tc.views[0]=(tc_sample){.serial=21,.generation=91,.img=(VkImage)1,.w=1440,.h=810,.fmt=122};
    ts_draw(1); ts_end();
    assert(ts_slots[1].producer==46 && ts_owner[1]==2 && s->touched);
    R.area.extent=(VkExtent2D){1920,1080}; R.cf[0]=43;
    tc.views[0]=(tc_sample){0};
    g_wk.n[1]=1;
    g_wk.r[1][0]=(vka_res){.what=VKA_R_TEX,.tid=21,.binding=10,.desc=1};
    VkDescriptorImageInfo im={.imageView=(VkImageView)4};
    g_w.n=1;
    g_w.w[0]=(VkWriteDescriptorSet){.dstBinding=10,.descriptorType=1,.pImageInfo=&im};
    td.passes=47; td.serial=22; td.generation=92;
    ts_draw(1); ts_input.generation++; ts_end();
    assert(!ts_slots[1].reader);
    ts_draw(1); ts_end();
    assert(ts_slots[1].reader==47);
    td.passes=49; td.serial=23; td.generation=93;
    g_wk.r[1][0].tid=22;
    ts_draw(1); ts_end();
    tv_push pc={.w=1440,.h=810};
    assert(!strcmp(ts_gate(1,&pc),"hud"));
    td.passes=51; td.hud_hits=td.hud_first=1;
    ts_draw(0); ts_end();
    assert(!ts_gate(1,&pc));
    ts_run(1,&pc);
    assert(ts_slots[1].reset && ts_slots[1].dispatched);
    pc.w=1008; assert(!strcmp(ts_gate(1,&pc),"viewport"));
    pc.w=1440; ts_owner[1]=8; assert(!strcmp(ts_gate(1,&pc),"expired"));
    memset(&td,0,sizeof td); memset(&tdw,0,sizeof tdw); memset(&td_tmp,0,sizeof td_tmp);
    memset(s,0,sizeof *s); td_used=0;
    memset(&g_w,0,sizeof g_w); memset(&g_wk,0,sizeof g_wk); memset(&R,0,sizeof R);
}
