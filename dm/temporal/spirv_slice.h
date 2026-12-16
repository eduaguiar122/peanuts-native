// Bounded, read-only SPIR-V evidence. Same parser on Android and in the CLI.
// This is not a validator. Follow SSA values back from output stores. Enumerate
// potential values of local temporaries and flag joins, aliases and unknowns.
#ifndef DM_TDK_SLICE_H
#define DM_TDK_SLICE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
enum { TS_WORDS=131072, TS_IDS=65536, TS_SOURCES=16, TS_MEMBERS=256 };
typedef struct {
    uint32_t set, binding, loads, low, high, dynamic;
} ts_source;
typedef struct {
    unsigned model, sinks, dot, matrix, divs, subs, images, queries, writes, unknown, merges, n;
    ts_source src[TS_SOURCES];
} ts_result;
typedef struct {
    uint32_t def, root, type, offset, constant, stride, set1, bind1, first_store;
    unsigned char known, pos, dynamic, used, storage;
} ts_id;
typedef struct { uint32_t type,index,value; } ts_member;
typedef struct {
    const uint32_t *w;
    uint32_t count,bound,head,tail,nmem;
    ts_member mem[TS_MEMBERS];
    ts_id *id;
    uint32_t *queue,*next;
    ts_result *r;
} ts_ctx;
static void ts_need(ts_ctx *c,uint32_t x) {
    if (!x || x>=c->bound) { c->r->unknown++; return; }
    if (!c->id[x].used) { c->id[x].used=1; c->queue[c->tail++]=x; }
}
static void ts_access(ts_ctx *c,ts_id *v,const uint32_t *a,uint32_t len) {
    if (!a[3] || a[3]>=c->bound) { c->r->unknown++; return; }
    ts_id base=c->id[a[3]];
    v->root=base.root; v->offset=base.offset; v->pos=base.pos;
    v->dynamic=base.dynamic;
    uint32_t type=base.type;
    for (uint32_t i=4;i<len;i++) {
        if (!type || type>=c->bound || !c->id[type].def) { v->dynamic=1; break; }
        const uint32_t *t=c->w+c->id[type].def;
        uint32_t op=t[0]&65535, n=t[0]>>16;
        if (!a[i] || a[i]>=c->bound || !c->id[a[i]].known) { v->dynamic=1; break; }
        uint32_t idx=c->id[a[i]].constant;
        uint64_t delta=0;
        if (op==30 && n>=2 && idx<n-2) { // struct
            int found=0;
            for (unsigned j=0;j<c->nmem;j++) {
                ts_member m=c->mem[j];
                if (m.type==type && m.index==idx) {
                    if (m.value==UINT32_MAX) v->pos=1;
                    else { delta=m.value; found=1; }
                }
            }
            if (!found) v->dynamic=1;
            type=t[2+idx];
        } else if ((op==28 || op==29) && n>=3 && c->id[type].stride) {
            delta=(uint64_t)idx*c->id[type].stride; type=t[2];
        } else if (op==23 && n==4 && idx<t[3] && t[2]<c->bound && c->id[t[2]].def) {
            const uint32_t *scalar=c->w+c->id[t[2]].def;
            if ((scalar[0]>>16)<3 || scalar[2]!=32) { v->dynamic=1; break; }
            delta=4ull*idx; type=t[2];
        } else { v->dynamic=1; break; }
        if (delta>UINT32_MAX-v->offset) { v->dynamic=1; break; }
        v->offset+=(uint32_t)delta;
    }
    v->type=type;
}
static void ts_load(ts_ctx *c,uint32_t ptr) {
    ts_result *r=c->r;
    if (!ptr || ptr>=c->bound) { r->unknown++; return; }
    ts_id v=c->id[ptr], base=c->id[v.root];
    if (!v.root) { r->unknown++; return; }
    if (base.storage==2 && base.bind1 && base.set1) {
        unsigned j=0;
        while (j<r->n && (r->src[j].binding!=base.bind1-1 || r->src[j].set!=base.set1-1)) j++;
        if (j==TS_SOURCES) { r->unknown++; return; }
        if (j==r->n) r->src[r->n++]=(ts_source){base.set1-1,base.bind1-1,0,UINT32_MAX,0,0};
        ts_source *s=&r->src[j]; s->loads++;
        if (v.dynamic) { s->dynamic++; return; }
        if (v.offset<s->low) s->low=v.offset;
        if (v.offset>s->high) s->high=v.offset;
    } else if (base.storage==6 || base.storage==7 || base.storage==3) {
        // Conservative union of stores to a local or private variable. Visit once.
        if (!base.first_store) { r->unknown++; return; }
        if (base.first_store==UINT32_MAX) return;
        c->id[v.root].first_store=UINT32_MAX;
        if (ptr!=v.root || c->next[base.first_store]) r->merges++;
        for (uint32_t at=base.first_store;at;at=c->next[at]) ts_need(c,c->w[at+2]);
    } else if (base.storage!=1 && base.storage!=0) r->unknown++;
}
static int ts_scan(const uint32_t *w,size_t words,ts_result *r) {
    memset(r,0,sizeof *r);
    if (!w || words<5 || words>TS_WORDS || w[0]!=0x07230203 || w[4] || !w[3] || w[3]>TS_IDS) return 0;
    ts_ctx c={.w=w,.count=(uint32_t)words,.bound=w[3],.r=r};
    c.id=calloc(c.bound,sizeof *c.id); c.queue=calloc(c.bound,sizeof *c.queue);
    c.next=calloc(words,sizeof *c.next);
    int ok=0, entry=0;
    if (!c.id || !c.queue || !c.next) goto done;
    for (uint32_t at=5;at<words;) {
        const uint32_t *a=w+at;
        unsigned n=a[0]>>16, op=a[0]&65535;
        if (!n || n>words-at) goto done;
        if (op==15 && n>=4) { r->model=a[1]; entry++; }
        if (op==71 && n>=4 && a[1]<c.bound) {
            ts_id *v=&c.id[a[1]];
            if (a[2]==33) v->bind1=a[3]+1;
            if (a[2]==34) v->set1=a[3]+1;
            if (a[2]==11 && a[3]==0) v->pos=1;
            if (a[2]==6) v->stride=a[3];
        }
        if (op==72 && n>=5 && (a[3]==35 || (a[3]==11 && a[4]==0))) {
            if (c.nmem<TS_MEMBERS) c.mem[c.nmem++]=(ts_member){a[1],a[2],a[3]==11?UINT32_MAX:a[4]};
            else r->unknown++;
        }
        if (op>=19 && op<=33 && n>=2 && a[1]<c.bound) c.id[a[1]].def=at;
        if (n>=3 && ((op>=41 && op<=52) || op==12 || op==55 || op==57 || op==59 ||
             op==61 || op==65 || op==66 || (op>=77 && op<=98) || (op>=100 && op<=215) || op==245)) {
            if (!a[2] || a[2]>=c.bound) goto done;
            ts_id *v=&c.id[a[2]]; v->def=at;
            if (op==43 && n==4) { v->constant=a[3]; v->known=1; }
            if (op==59 && n>=4 && a[1]<c.bound) {
                uint32_t k=c.id[a[1]].def;
                if (k && (w[k]&65535)==32 && (w[k]>>16)==4) v->type=w[k+3];
                v->root=a[2]; v->storage=(unsigned char)a[3];
            }
            if ((op==65 || op==66) && n>=5) ts_access(&c,v,a,n);
        }
        if (op==62 && n>=3 && a[1]<c.bound) {
            ts_id v=c.id[a[1]], *base=&c.id[v.root];
            if (v.root) { c.next[at]=base->first_store; base->first_store=at; }
            if (base->storage==3 && ((r->model==0 && v.pos) || r->model==4)) {
                r->sinks++; ts_need(&c,a[2]);
            }
        }
        if (op==99 && n>=4) { r->writes++; r->sinks++; ts_need(&c,a[3]); }
        if (op==103 || op==104) r->queries++;
        if (op>=87 && op<=98) r->images++;
        at+=n;
    }
    if (entry!=1) goto done;
    while (c.head<c.tail) {
        uint32_t x=c.queue[c.head++], at=c.id[x].def;
        if (!at) { r->unknown++; continue; }
        const uint32_t *a=w+at;
        unsigned n=a[0]>>16, op=a[0]&65535, start=3, end=n, step=1;
        if (op==61 && n>=4) { ts_load(&c,a[3]); continue; }
        if ((op>=41 && op<=46) || (op==45)) continue;
        if (op==12) start=5; // ExtInst
        else if (op==79 || op==82) end=5;
        else if (op==81) end=4;
        else if (op==245) { step=2; r->merges++; }
        else if (op==169) r->merges++;
        else if (op>=87 && op<=98) { end=5; if (n>5) r->unknown++; }
        else if (!(op==77 || op==78 || op==80 || op==83 || op==84 || op==86 ||
                   (op>=109 && op<=205))) { r->unknown++; continue; }
        if (end>n || start>=end) { r->unknown++; continue; }
        r->dot+=op==148; r->matrix+=op>=143 && op<=146;
        r->divs+=op==136; r->subs+=op==131;
        for (unsigned i=start;i<end;i+=step) ts_need(&c,a[i]);
    }
    ok=1;
done:
    free(c.id); free(c.queue); free(c.next);
    return ok;
}
#endif
