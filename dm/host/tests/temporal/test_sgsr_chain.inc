// Replay the two sampled views and a later HUD-like blend, independently
// of the Vulkan test that executes the actual shaders.
enum { TS_W=1440,TS_H=810,TS_X=1920,TS_Y=1080,TS_N=TS_W*TS_H,TS_GRID=144,TS_RING=6*TS_N,TS_BYTES=TS_GRID*16 };
static struct {vka_span store;} ts_gpu;
static int ts_dispatch(VkCommandBuffer cb,unsigned i,const tv_push *pc,int reset){return 1;}
static int ts_times(unsigned i,double *t){return 0;}
#include "vka_tdk_sgsr.inc"
#include <fcntl.h>
#include <unistd.h>
// One grid of a dispatched output in the layout ts_report reads: zero history
// after a reset, a wrong tag where the output is rejected.
static void ts_fill(unsigned i,int reset,int broken) {
    for (unsigned j=0;j<TS_GRID;j++) {
        uint16_t p[4]={0x3800,0x3800,0x3800,reset?0:0x3800};
        uint32_t o=TS_RING+i*(TS_BYTES/4)+2*(TS_GRID+j),pair[2]={0x34000000u,(broken?0x5b000000u:0x5a000000u)|o};
        memcpy(ts_gpu.store.ptr+4ull*TS_RING+i*TS_BYTES+j*8,p,8);
        memcpy(ts_gpu.store.ptr+4ull*o,pair,8);
    }
}
// Keep the report lines out of the replay log the archive tests read.
static const char *ts_quiet(unsigned i,const char *motion) {
    fflush(stdout); int out=dup(1),null=open("/dev/null",O_WRONLY);
    assert(out>=0 && null>=0); dup2(null,1); close(null);
    const char *gate=ts_report(i,motion);
    fflush(stdout); dup2(out,1); close(out);
    return gate;
}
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
    // A rejected output ends its history: outputs of the same chain recorded
    // before the report are "history", the next one recorded starts afresh.
    ts_owner[1]=2;
    ts_gpu.store.ptr=calloc(1,4ull*TS_RING+TD_COUNT*TS_BYTES); assert(ts_gpu.store.ptr);
    for (unsigned i=2;i<6;i++) {
        ts_slots[i]=ts_slots[1]; ts_slots[i].dispatched=0;
        ts_owner[i%TV_PLANES]=i+1;
        td_queue[i].job.v=(vt_view){.frame=54+i,.w=1440,.h=810}; td_queue[i].last_write=30;
    }
    ts_run(2,&pc); ts_run(3,&pc);
    assert(!ts_slots[2].reset && !ts_slots[3].reset && ts_slots[3].chain==1);
    ts_fill(1,1,0); ts_fill(2,0,1); ts_fill(3,0,0);
    assert(!strcmp(ts_quiet(1,NULL),"ok") && !strcmp(ts_quiet(2,NULL),"validation"));
    assert(!strcmp(ts_quiet(3,NULL),"history"));
    ts_run(4,&pc); ts_run(5,&pc);
    assert(ts_slots[4].reset && !ts_slots[5].reset && ts_slots[5].chain==4);
    ts_fill(4,1,0); ts_fill(5,0,0);
    assert(!strcmp(ts_quiet(4,NULL),"ok") && !strcmp(ts_quiet(5,NULL),"ok"));
    assert(!strcmp(ts_quiet(5,"view"),"view"));
    free(ts_gpu.store.ptr); ts_gpu.store.ptr=NULL;
    memset(ts_slots,0,sizeof ts_slots); memset(&td_queue[2],0,4*sizeof *td_queue);
    memset(&td,0,sizeof td); memset(&tdw,0,sizeof tdw); memset(&td_tmp,0,sizeof td_tmp);
    memset(s,0,sizeof *s); td_used=0;
    memset(&g_w,0,sizeof g_w); memset(&g_wk,0,sizeof g_wk); memset(&R,0,sizeof R);
}
