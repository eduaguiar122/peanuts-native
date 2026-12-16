// Up to 12 by 7 witnesses for the 1920 by 1080 maximum supported by tv_record.
// Per point: FP32 center velocity/depth, status, footprint index and four D24
// values, then the RGBA16F output. Each word is eight hex digits, high nibble first.
#ifndef TDK_WITNESS_H
#define TDK_WITNESS_H
#include <stdint.h>
#include <string.h>
enum { TV_GRID_WORDS=64*36*4, TV_SAMPLE_WORDS=TV_GRID_WORDS+12*7*8, TV_ROW_BYTES=12*11*8+1 };
static inline int tv_row(const uint8_t *sample,unsigned w,unsigned y,uint32_t stamp,char out[TV_ROW_BYTES]) {
    const char hex[]="0123456789abcdef";
    if (w>1920 || y>=1080 || y%160!=16) return 0;
    char *p=out;
    for (unsigned x=16;x<w;x+=160) {
        uint32_t a[12];
        memcpy(a,sample+16*((y>>5)*64+(x>>5)),16);
        memcpy(a+4,sample+4*(TV_GRID_WORDS+8*(y/160*12+x/160)),32);
        if (a[11]!=stamp || (a[3]&~1023u)!=stamp) return 0;
        for (int k=0;k<11;k++) for (int n=28;n>=0;n-=4) *p++=hex[(a[k]>>n)&15];
    }
    *p=0;
    return 1;
}
#endif
