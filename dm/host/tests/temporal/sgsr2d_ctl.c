// The mode D controller (vka_sgsr2d_ctl.h) against the prototype's series (peanuts-docs/reference/sgsr2-d/2-prototipo.html): the same frame model and random
// sequence, so the counts below are the prototype's to the frame. cc -std=c11 -ffp-contract=off sgsr2d_ctl.c -lm
#include "../../../gfx/vk_android/vka_sgsr2d_ctl.h"
#include <math.h>
#include <stdlib.h>

static uint32_t seed;
static double rnd(void) {   // the prototype's LCG, with JavaScript's double arithmetic and ToInt32
    double d = (double)seed * 1103515245.0; d += 12345.0;
    seed = (uint32_t)((uint64_t)d & 0x7fffffffu); return seed / (double)0x7fffffff;
}
static double gauss(void) { double u = 0, v = 0; while (!u) u = rnd(); while (!v) v = rnd(); return sqrt(-2 * log(u)) * cos(2 * M_PI * v); }
static double game_ms(int mhz) { return mhz == 1000 ? 16.0 : mhz == 834 ? 18.2 : mhz == 422 ? 21.4 : 31.8; }
static double sgsr_ms(int mhz) { return 5.36 * 366 / mhz; }   // dev18: p50 of the three passes at the 366 MHz cap

typedef struct { const char *scene; int mhz, frames; } step;
typedef struct { uint64_t ran, resets, fall, guard, n[SD_NREASON]; } outcome;

static outcome run(const step *st, int nst) {
    sd_ctl c; sd_init(&c); seed = 7; int i = 0;
    for (int s = 0; s < nst; s++) for (int k = 0; k < st[s].frames; k++, i++) {
        sd_frame f = {1, 1, 0, 1, 1, 0, 1440, 810, 0};
        double g = game_ms(st[s].mhz) * (1 + 0.08 * gauss());
        const char *sc = st[s].scene;
        if (!strcmp(sc, "combat")) g *= 1.08;
        if (!strcmp(sc, "cut") && i % 90 == 45) f.cut = 1;
        if (!strcmp(sc, "menu")) f.producer = f.reader = i % 120 < 40;
        if (!strcmp(sc, "reader")) f.reader_aa = 1;
        if (i % 400 == 399) f.camera = 0;
        f.est_ms = g + sgsr_ms(st[s].mhz);
        sd_reason why; sd_decide(&c, &f, 1, &why);
    }
    outcome o = {c.ran, c.resets, c.fallbacks, c.guarded, {0}}; memcpy(o.n, c.n, sizeof o.n); return o;
}

static int fails;
static void expect(const char *name, outcome o, uint64_t ran, uint64_t resets, uint64_t fall, uint64_t guard, const char *reasons) {
    char got[256] = ""; size_t k = 0;
    for (int i = 1; i < SD_NREASON; i++) if (o.n[i]) k += snprintf(got + k, sizeof got - k, "%s%s:%llu", k ? "," : "", sd_reason_name[i], (unsigned long long)o.n[i]);
    int ok = o.ran == ran && o.resets == resets && o.fall == fall && o.guard == guard && !strcmp(got, reasons);
    printf("%s %s: ran=%llu resets=%llu fallback=%llu guard=%llu %s\n", ok ? "ok  " : "FAIL", name, (unsigned long long)o.ran, (unsigned long long)o.resets,
           (unsigned long long)o.fall, (unsigned long long)o.guard, got);
    fails += !ok;
}

int main(void) {
    // The prototype's counts (2-prototipo.html, window.proto.simulate), reasons in this header's order
    expect("exploration 422 MHz", run((step[]){{"explore", 422, 300}}, 1), 300, 1, 0, 0, "reset_first:1");
    expect("exploration 366 MHz: paused", run((step[]){{"explore", 366, 300}}, 1), 59, 1, 0, 241, "reset_first:1,guard:241");
    expect("heat 1000 -> 366 -> 834", run((step[]){{"explore", 1000, 300}, {"explore", 366, 300}, {"explore", 834, 300}}, 3), 479, 3, 1, 420,
           "camera:1,reset_first:1,reset_gap:1,reset_resume:1,guard:420");
    expect("combat 834 MHz", run((step[]){{"combat", 834, 300}}, 1), 300, 1, 0, 0, "reset_first:1");
    expect("cuts 834 MHz", run((step[]){{"cut", 834, 300}}, 1), 300, 4, 0, 0, "reset_first:1,reset_cut:3");
    expect("menu 834 MHz", run((step[]){{"menu", 834, 300}}, 1), 120, 3, 180, 0, "producer:180,reset_first:1,reset_gap:2");
    expect("reader that anti-aliases", run((step[]){{"reader", 834, 300}}, 1), 0, 0, 300, 0, "reader_aa:300");

    // Off: nothing counted, nothing decided
    { sd_ctl c; sd_init(&c); sd_frame f = {1, 1, 0, 1, 1, 0, 1440, 810, 20}; sd_reason w;
      int ok = sd_decide(&c, &f, 0, &w) == SD_OFF && !c.frames && w == SD_NONE; printf("%s off\n", ok ? "ok  " : "FAIL"); fails += !ok; }
    // Another allocation resets; the GPU's flags are counted after the fence
    { sd_ctl c; sd_init(&c); sd_frame f = {1, 1, 0, 1, 1, 0, 1440, 810, 20}; sd_reason w;
      sd_decide(&c, &f, 1, &w); sd_decide(&c, &f, 1, &w); int plain = w == SD_NONE;
      f.img_w = 1280; f.img_h = 720; int k = sd_decide(&c, &f, 1, &w);
      sd_gpu_note(&c, SD_GPU_CUT); sd_gpu_note(&c, SD_GPU_CAMERA | SD_GPU_CUT); sd_gpu_note(&c, 0);
      char line[256]; sd_log(&c, line, sizeof line, 1, 4.65, 4.80, 422);
      int ok = plain && k == SD_RESET && w == SD_R_SIZE && c.resets == 4 &&
               !strcmp(line, "sgsr2: f=3 state=on ran=3 resets=4 fallback=0 guard=0 ms_p50/p95=4.65/4.80 cap=422 reasons=reset_first:1,reset_size:1,gpu_cut:1,gpu_camera:1");
      printf("%s size reset, GPU notes and the log line: %s\n", ok ? "ok  " : "FAIL", line); fails += !ok; }
    printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails != 0;
}
