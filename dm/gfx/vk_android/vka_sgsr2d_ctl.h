// SGSR2 in place of the game's scale (mode D, DM_VK_SGSR2): the per-frame decision, plain C with no Vulkan, so the host tests run it as is.
// The port of decide() in peanuts-docs/reference/sgsr2-d/2-prototipo.html, with the same series in dm/host/tests/temporal/sgsr2d_ctl.c.
//   Gates (R7), known when the frame is recorded: the reader keeps the game's own texture this frame.
//   Guard (R8): the frame's GPU time with D (the game's own plus D's cost) as a p90 over a sliding window of 60 frames; above the 33.33 ms budget D pauses.
//     While paused, whole windows are checked; two in a row under the budget less 2 ms resume it.
//   Resets (R9) decided on the CPU: first frame, a cut the CPU knows of, another allocation size, the first frame after a fallback (gap), the guard's resume.
//     A camera cut and a camera the GPU could not decode reset the history on the GPU in the same frame (the camera is only there); the CPU counts them after
//     the fence (sd_gpu_note).
// A change of the active area (dynamic resolution) does not reset: D scales the history by the areas (R12).
#ifndef VKA_SGSR2D_CTL_H
#define VKA_SGSR2D_CTL_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { SD_WINDOW = 60, SD_RESUME_WINDOWS = 2 };
#define SD_BUDGET_MS (1000.0 / 30.0)
#define SD_RESUME_MARGIN_MS 2.0

typedef enum { SD_OFF, SD_RAN, SD_RESET, SD_FALL, SD_GUARD } sd_kind;
typedef enum {
    SD_NONE,
    SD_G_PRODUCER, SD_G_READER, SD_G_READER_AA, SD_G_DEPTH, SD_G_CAMERA,   // gates
    SD_R_FIRST, SD_R_CUT, SD_R_SIZE, SD_R_GAP, SD_R_RESUME,                // CPU resets
    SD_R_GPU_CUT, SD_R_GPU_CAMERA,                                         // GPU resets, counted after the fence
    SD_PAUSED,                                                             // frames the guard held back
    SD_NREASON
} sd_reason;
static const char *const sd_reason_name[SD_NREASON] = {"", "producer", "reader", "reader_aa", "depth", "camera", "reset_first", "reset_cut", "reset_size",
                                                       "reset_gap", "reset_resume", "gpu_cut", "gpu_camera", "guard"};
enum { SD_GPU_CUT = 1, SD_GPU_CAMERA = 2 };   // the camera pass's flags

typedef struct {
    uint8_t producer, reader, reader_aa, depth, camera, cut;   // camera: the UBO slot is confirmed (D1a); cut: a discontinuity the CPU knows of
    uint32_t img_w, img_h;                                     // the producer's allocation
    double est_ms;                                             // the frame's GPU time with D: the game's own plus D's cost (the last measured when D did not run)
} sd_frame;

typedef struct {
    uint8_t first, last_ran, suspended, ok_windows;
    sd_reason after;   // the reset for the next frame that runs after one that did not: a gap, or the guard's resume
    uint32_t img_w, img_h;
    double est[SD_WINDOW]; int nest, head;
    uint64_t frames, ran, resets, fallbacks, guarded, n[SD_NREASON];
} sd_ctl;

static inline void sd_init(sd_ctl *s) { memset(s, 0, sizeof *s); s->first = 1; s->after = SD_R_GAP; }

static inline double sd_p90(const sd_ctl *s) {
    double a[SD_WINDOW]; int n = s->nest;
    for (int i = 0; i < n; i++) {   // insertion sort: 60 values a frame
        double v = s->est[(s->head + i) % SD_WINDOW]; int j = i;
        for (; j > 0 && a[j - 1] > v; j--) a[j] = a[j - 1];
        a[j] = v;
    }
    int k = (int)(0.9 * n); return n ? a[k < n ? k : n - 1] : 0;
}

static inline void sd_guard(sd_ctl *s, double ms) {
    if (s->nest < SD_WINDOW) s->est[(s->head + s->nest++) % SD_WINDOW] = ms;
    else { s->est[s->head] = ms; s->head = (s->head + 1) % SD_WINDOW; }
    if (s->nest < SD_WINDOW) return;
    double q = sd_p90(s);
    if (!s->suspended && q > SD_BUDGET_MS) { s->suspended = 1; s->ok_windows = 0; s->nest = s->head = 0; }
    else if (s->suspended) {
        if (q < SD_BUDGET_MS - SD_RESUME_MARGIN_MS) { if (++s->ok_windows >= SD_RESUME_WINDOWS) { s->suspended = 0; s->last_ran = 0; s->after = SD_R_RESUME; } }
        else s->ok_windows = 0;
        s->nest = s->head = 0;
    }
}

// on: DM_VK_SGSR2 with the 810p-1080p scale (R1, R2). *why: the gate or the reset, SD_NONE for a plain run.
static inline sd_kind sd_decide(sd_ctl *s, const sd_frame *f, int on, sd_reason *why) {
    *why = SD_NONE;
    if (!on) return SD_OFF;
    s->frames++;
    sd_reason gate = !f->producer ? SD_G_PRODUCER : !f->reader ? SD_G_READER : f->reader_aa ? SD_G_READER_AA : !f->depth ? SD_G_DEPTH : !f->camera ? SD_G_CAMERA : SD_NONE;
    sd_guard(s, f->est_ms);
    if (s->suspended) { s->guarded++; s->n[*why = SD_PAUSED]++; return SD_GUARD; }
    if (gate) { s->last_ran = 0; s->after = SD_R_GAP; s->fallbacks++; s->n[*why = gate]++; return SD_FALL; }
    int sized = s->img_w || s->img_h, resized = sized && (f->img_w != s->img_w || f->img_h != s->img_h);
    sd_reason r = s->first ? SD_R_FIRST : f->cut ? SD_R_CUT : resized ? SD_R_SIZE : !s->last_ran ? s->after : SD_NONE;
    s->first = 0; s->img_w = f->img_w; s->img_h = f->img_h; s->last_ran = 1; s->after = SD_R_GAP; s->ran++;
    if (!r) return SD_RAN;
    s->resets++; s->n[*why = r]++; return SD_RESET;
}

// After the fence: the camera pass's flags for a frame D ran (a cut, or a camera it could not decode, reset the history on the GPU)
static inline void sd_gpu_note(sd_ctl *s, unsigned flags) {
    if (flags & SD_GPU_CAMERA) { s->resets++; s->n[SD_R_GPU_CAMERA]++; }
    else if (flags & SD_GPU_CUT) { s->resets++; s->n[SD_R_GPU_CUT]++; }
}

// R15: one line every 300 frames. p50/p95: D's passes from their timestamps (negative: none yet); cap: the GPU's clock cap in MHz (0: unknown).
static inline int sd_log(const sd_ctl *s, char *b, size_t n, int on, double p50, double p95, int cap) {
    int k = snprintf(b, n, "sgsr2: f=%llu state=%s ran=%llu resets=%llu fallback=%llu guard=%llu ms_p50/p95=", (unsigned long long)s->frames,
                     s->suspended ? "guard" : on ? "on" : "off", (unsigned long long)s->ran, (unsigned long long)s->resets, (unsigned long long)s->fallbacks,
                     (unsigned long long)s->guarded);
    if (k >= 0 && (size_t)k < n) k += p50 < 0 ? snprintf(b + k, n - k, "-") : snprintf(b + k, n - k, "%.2f/%.2f", p50, p95);
    if (k >= 0 && (size_t)k < n && cap > 0) k += snprintf(b + k, n - k, " cap=%d", cap);
    if (k >= 0 && (size_t)k < n) k += snprintf(b + k, n - k, " reasons=");
    for (int i = 1, first = 1; i < SD_NREASON && k >= 0 && (size_t)k < n; i++)
        if (s->n[i]) { k += snprintf(b + k, n - k, "%s%s:%llu", first ? "" : ",", sd_reason_name[i], (unsigned long long)s->n[i]); first = 0; }
    return k;
}
#endif
