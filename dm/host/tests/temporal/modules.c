#define _GNU_SOURCE
// Exercise the Android module sampler with a real zstd stream and delayed callback.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <openssl/sha.h>
#include <zstd.h>
#include "vka_shlib.h"
#define TD_TEST_MODULES 1
#define VKA_NSTAGE 8
#define VLOG(...) do { printf("[dm] [vk] "); printf(__VA_ARGS__); puts(""); } while(0)
#define TDLOG(k,fmt,...) VLOG("tdk: " k " ns=1 tid=1 phase=1 f=2 " fmt,__VA_ARGS__)
#define plat_sha256(ptr,n,d) SHA256((const unsigned char *)(ptr),n,d)
typedef struct {uint64_t key; const dmsh_vk_entry *e; const vka_shlib *lib;} vka_shader;
static struct {unsigned module[8];} td;
static struct {unsigned phase, frame, step;} tdw={1,2,1};
static unsigned long long td_time(void) {return 1;}
static void (*callback)(void *);
static void *arg;
static void vka_after(uint64_t f,void (*fn)(void *),void *p) {assert(f==27); callback=fn; arg=p;}
#include "vka_tdk_modules.inc"
int main(int argc,char **argv) {
    assert(argc==2);
    FILE *in=fopen(argv[1],"rb"); assert(in);
    uint8_t src[8192], compressed[16384];
    size_t n=fread(src,1,sizeof src,in); assert(n>20 && n<sizeof src); fclose(in);
    size_t bytes=ZSTD_compress(compressed,sizeof compressed,src,n,1); assert(!ZSTD_isError(bytes));
    dmsh_vk_header h={.abi="synthetic",.vk_chain="synthetic"};
    dmsh_vk_entry e={.key=11,.mod_count=1,.bind_count=1};
    dmsh_vk_module m={.size=n,.stored=bytes,.codec=DMSH_VK_CODEC_ZSTD,.variant=DMSH_VK_MOD_BASE};
    vka_shlib lib={.h=&h,.mod=&m,.blob=compressed};
    vka_shader sh={11,&e,&lib};
    tm_observe(&sh,0); td.module[0]=0; tm_observe(&sh,0);
    assert(tm_used==1 && tm_jobs[0].words);
    tm_commit(27,1);
    assert(callback && tm_jobs[0].words);
    memset(compressed,0,bytes);
    callback(arg);
    assert(!tm_jobs[0].words);
    m.codec=DMSH_VK_CODEC_RAW; lib.blob=src; m.stored=n; sh.key=e.key=12;
    tm_observe(&sh,0);
    assert(tm_used==2 && tm_jobs[1].words);
    tm_commit(28,0);
    assert(!tm_jobs[1].words);
    return 0;
}
