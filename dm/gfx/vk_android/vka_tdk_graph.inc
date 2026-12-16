// The replay thread is the sole producer of graph events. Group bindings by
// operation so simultaneous compute inputs are consumed before any of its stores.
// A missing descriptor or budget is a break in provenance, never a zero texture.
static void td_edges(unsigned stage, uint64_t shader) {
    if (!td.graph) return;
    char fields[1300]=""; size_t pos=0;
    unsigned count=0,missing=0,limited=0;
    for (int i=0;i<g_wk.n[stage];i++) {
        const vka_res *r=&g_wk.r[stage][i];
        if (r->what!=VKA_R_TEX && r->what!=VKA_R_IMG) continue;
        if (count+missing>=16 || pos+140>=sizeof fields) { limited++; continue; }
        VkImageView view=VK_NULL_HANDLE;
        for (unsigned a=0;a<g_w.n;a++) {
            const VkWriteDescriptorSet *w=&g_w.w[a];
            if (w->dstBinding==r->binding && w->dstArrayElement==r->elem &&
                w->descriptorType==r->desc && w->pImageInfo) {
                view=w->pImageInfo->imageView;
                break;
            }
        }
        vka_tdk_view x;
        if (!vka_tex_tdk_view(r->tid,view,&x)) { missing++; continue; }
        unsigned rw=r->what==VKA_R_IMG && (r->flags&(DMSH_VK_BF_RW|DMSH_VK_BF_ATOMIC));
        int n=snprintf(fields+pos,sizeof fields-pos," b%u=%u/%u/%u/%llu/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u",
            count,r->binding,r->elem,rw,(unsigned long long)x.serial,x.generation,x.storage,
            x.format,x.aspect,x.mip,x.levels,x.layer,x.layers,x.w,x.h);
        if (n<0 || (size_t)n>=sizeof fields-pos) { fields[pos]=0; limited++; continue; }
        pos+=(size_t)n; count++;
    }
    td.missing+=missing;
    td.limited+=limited;
    TDLOG("edges","p=%u draw=%u cs=%u shader=%016llx stage=%u count=%u unresolved=%u limited=%u%s",
        stage==5?0:td.passes,stage==5?0:td.draws,stage==5?td.cs:0,
        (unsigned long long)shader,stage,count,missing,limited,fields);
}
