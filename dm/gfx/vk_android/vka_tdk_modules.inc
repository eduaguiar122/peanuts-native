// Inspect a bounded sample of base library modules. No shader replacement,
// device object, pipeline change or pointer into the pack in completion jobs.
#if defined(__ANDROID__) || defined(TD_TEST_MODULES)
#include "../../temporal/spirv_slice.h"
typedef struct {
    uint64_t shader, frame;
    unsigned phase, stage, variants, bindings;
    uint32_t *words;
    size_t bytes;
    char chain[17], abi[13];
} td_module;
static td_module tm_jobs[64];
static unsigned tm_used,tm_sent,tm_by_stage[VKA_NSTAGE];
static void tm_done(void *arg) {
    td_module *m=arg;
    unsigned long long start=td_time();
    ts_result r;
    int valid=ts_scan(m->words,m->bytes/4,&r);
    uint8_t digest[32]; char hex[65];
    plat_sha256(m->words,m->bytes,digest);
    free(m->words); m->words=NULL;
    for (unsigned i=0;i<32;i++) snprintf(hex+2*i,3,"%02x",digest[i]);
    char src[850]=""; size_t cursor=0;
    for (unsigned i=0;valid && i<r.n;i++) {
        ts_source s=r.src[i];
        int n=snprintf(src+cursor,sizeof src-cursor," u%u=%u/%u/%u/%lld/%lld/%u",i,
            s.set,s.binding,s.loads,s.low==UINT32_MAX?-1LL:(long long)s.low,
            s.low==UINT32_MAX?-1LL:(long long)s.high,s.dynamic);
        if (n<0 || (size_t)n>=sizeof src-cursor) { src[cursor]=0; r.n=i; r.unknown++; break; }
        cursor+=(size_t)n;
    }
    VLOG("tdk: module ns=%llu tid=%d phase=%u f=%llu shader=%016llx stage=%u scope=base variants=%u bindings=%u chain=%s abi=%s bytes=%zu sha256=%s status=%s model=%u sinks=%u dot=%u matrix=%u div=%u sub=%u images=%u queries=%u writes=%u unknown=%u merges=%u sources=%u analysis_ns=%llu%s",
        td_time(),(int)gettid(),m->phase,(unsigned long long)m->frame,(unsigned long long)m->shader,
        m->stage,m->variants,m->bindings,m->chain,m->abi,m->bytes,hex,valid?"inspected":"unsupported",
        r.model,r.sinks,r.dot,r.matrix,r.divs,r.subs,r.images,r.queries,r.writes,r.unknown,r.merges,
        valid?r.n:0,td_time()-start,src);
}
static void tm_observe(const vka_shader *sh,unsigned stage) {
    if (!sh || !sh->e || !sh->lib || !sh->lib->h || !tdw.step || stage>=VKA_NSTAGE ||
        td.module[stage] || tm_used>=64 || tm_by_stage[stage]>=(stage==5?8u:28u)) return;
    for (unsigned i=0;i<tm_used;i++)
        if (tm_jobs[i].shader==sh->key && tm_jobs[i].stage==stage) return;
    const dmsh_vk_module *mod=vka_shlib_module(sh->lib,sh->e,DMSH_VK_MOD_BASE);
    td.module[stage]=1; tm_by_stage[stage]++;
    td_module *m=&tm_jobs[tm_used++];
    m->shader=sh->key; m->frame=tdw.frame; m->phase=tdw.phase; m->stage=stage;
    m->variants=sh->e->mod_count; m->bindings=sh->e->bind_count;
    vka_shlib_str(sh->lib->h->vk_chain,m->chain);
    memcpy(m->abi,sh->lib->h->abi,12); m->abi[12]=0;
    if (!m->abi[0]) strcpy(m->abi,"unknown");
    char err[96];
    const char *why=!mod?"no_base":mod->size<20 || mod->size>TS_WORDS*4 || (mod->size&3)?"size":
        getenv("DM_VK_SPV_OVERRIDE")?"override":NULL;
    if (!why) m->words=vka_shlib_spirv(sh->lib,mod,&m->bytes,err,sizeof err);
    if (!m->words)
        TDLOG("module","shader=%016llx stage=%u scope=base status=%s",(unsigned long long)m->shader,stage,why?why:"unpack");
}
static void tm_commit(uint64_t fence,int submitted) {
    while (tm_sent<tm_used) {
        td_module *m=&tm_jobs[tm_sent++];
        if (!m->words) continue;
        if (submitted) vka_after(fence,tm_done,m);
        else { free(m->words); m->words=NULL; }
    }
}
#else
#define tm_observe(sh,stage) ((void)0)
#define tm_commit(fence,submitted) ((void)0)
#endif
