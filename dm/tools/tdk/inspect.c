// CLI for the same read-only slice as the Android diagnostic. Use spirv-val first.
#include <stdio.h>
#include "../../temporal/spirv_slice.h"
int main(int argc,char **argv) {
    if (argc!=2) return 2;
    FILE *fp=fopen(argv[1],"rb");
    if (!fp) return 2;
    uint32_t *w=malloc(TS_WORDS*4+1);
    if (!w) { fclose(fp); return 2; }
    size_t n=fread(w,1,TS_WORDS*4+1,fp);
    ts_result r;
    int good=!ferror(fp) && !(n%4) && ts_scan(w,n/4,&r);
    fclose(fp); free(w);
    if (!good) return 1;
    printf("{\"model\":%u,\"sinks\":%u,\"matrix\":%u,\"dots\":%u,\"div\":%u,\"sub\":%u,\"queries\":%u,\"images\":%u,\"writes\":%u,\"unknown\":%u,\"merges\":%u,\"sources\":[",
        r.model,r.sinks,r.matrix,r.dot,r.divs,r.subs,r.queries,r.images,r.writes,r.unknown,r.merges);
    for (unsigned i=0;i<r.n;i++) {
        ts_source s=r.src[i];
        printf("%s{\"set\":%u,\"binding\":%u,\"loads\":%u,\"min_offset\":%lld,\"max_offset\":%lld,\"dynamic\":%u}",
            i?",":"",s.set,s.binding,s.loads,s.low==UINT32_MAX?-1LL:(long long)s.low,
            s.low==UINT32_MAX?-1LL:(long long)s.high,s.dynamic);
    }
    puts("]}");
    return 0;
}
