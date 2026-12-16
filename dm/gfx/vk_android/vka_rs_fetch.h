// Experimental selective scaling, fragment stage only. Keep the pack intact. The translator's texture
// helper sees 1.0, then the last integer coordinate of each direct fetch is mapped using that binding's
// own factor. Slots 49..72 belong to this module only. render_scale[0] still governs gl_FragCoord.
#ifndef VKA_RS_FETCH_H
#define VKA_RS_FETCH_H
#include "vka_resscale.h"

static inline int vkrs_slot(const vkrs_fb *fb, uint32_t b) {
    for (unsigned i = 0; i < fb->n; ++i) if (fb->b[i] == b) return (int)i;
    return -1;
}
enum { VKRS_FIRST_SLOT = 73 - VKRS_FB_MAX };
typedef struct {
    uint32_t type, src, bind, value, def;
    uint8_t set, constant, stride, coord, image, frag, offset, bound;
} vkrs_def;

// Only an unambiguous set 0 binding, single descriptor, signed ivec2 or ivec3 coordinates and
// simple level fetches. Any unsupported instruction on the path rejects the entire transformation.
static inline uint32_t *vkrs_rewrite(const uint32_t *w, size_t nw, uint32_t support, const vkrs_fb *fb, size_t *out) {
    *out = 0;
    if (!fb || fb->all || !fb->n || fb->n > VKRS_FB_MAX || nw < 5 || w[0] != 0x07230203 || !w[3] ||
        w[3] > (1u << 20) || nw > (1u << 23)) return NULL;
    for (unsigned i = 0; i < fb->n; ++i) if (fb->ops[i] != VKRS_FETCH) return NULL;
    uint32_t limit = w[3], next = limit, f32 = 0, i32 = 0, boolean = 0, frag = 0, vec4 = 0;
    uint32_t ubo = 0, pf = 0, entry = 0, member = 0, zero = 0, sites = 0, mask = 0, first = 0, array = 0;
    vkrs_def *id = calloc(limit, sizeof *id);
    if (!id) return NULL;
    uint32_t *o = NULL;
#define RS_REQUIRE(c) do { if (!(c)) goto reject; } while (0)
#define RS_ID(x) ((x) && (x) < limit)
    for (size_t p = 5; p < nw;) {
        const uint32_t *a = w + p;
        unsigned op = *a & 65535, n = *a >> 16;
        RS_REQUIRE(n && n <= nw - p);
        if (op == 15) { RS_REQUIRE(!entry && n >= 4 && a[1] == 4); entry = (uint32_t)p; }
        if (op == 54 && !first) first = (uint32_t)p;
        if (op == 71 && n >= 4 && RS_ID(a[1])) {
            vkrs_def *t = &id[a[1]];
            if (a[2] == 33) { t->bind = a[3]; t->bound = 1; }
            if (a[2] == 34) t->set = a[3] != 0;
            if (a[2] == 11 && a[3] == 15) t->frag = 1;
            if (a[2] == 6 && a[3] == 16) t->stride = 1;
        }
        if (op == 72 && n == 5 && RS_ID(a[1]) && a[2] == 5 && a[3] == 35 && a[4] == 192) id[a[1]].offset = 1;
        if (op >= 19 && op <= 33 && n >= 2 && RS_ID(a[1])) {
            vkrs_def *t = &id[a[1]]; t->def = (uint32_t)p;
            if (op == 20) boolean = a[1];
            if (op == 21 && n == 4 && a[2] == 32 && a[3] == 1) i32 = a[1];
            if (op == 22 && n == 3 && a[2] == 32) f32 = a[1];
            if (op == 23 && n == 4 && a[2] == i32 && (a[3] == 2 || a[3] == 3)) t->coord = (uint8_t)a[3];
            if (op == 23 && n == 4 && a[2] == f32 && a[3] == 4) vec4 = a[1];
            if (op == 25 && n >= 9 && a[3] == 1 && !a[6] && a[5] <= 1 && a[7] == 1) t->image = 2 + a[5];
            if (op == 32 && n == 4 && a[2] == 2 && a[3] == f32) pf = a[1];
        }
        if (op == 43 && n == 4 && RS_ID(a[2])) {
            id[a[2]].constant = 1; id[a[2]].value = a[3];
            if (a[1] == i32 && a[3] == 0) zero = a[2];
        }
        if (op == 59 && n >= 4 && RS_ID(a[2]) && RS_ID(a[1])) {
            vkrs_def *v = &id[a[2]];
            if (a[3] == 2 && v->bound && v->bind == support && !v->set) ubo = a[2];
            if (a[3] == 1 && v->frag) frag = a[2];
            v->type = a[1]; v->src = a[2];
        }
        if ((op == 61 || op == 83 || op == 86 || op == 100) && n >= 4 && RS_ID(a[2]) && RS_ID(a[3])) {
            id[a[2]].type = a[1]; id[a[2]].src = id[a[3]].src;
        }
        if (n >= 3 && RS_ID(a[1]) && id[a[1]].coord && RS_ID(a[2])) id[a[2]].type = a[1];
        if ((op == 65 || op == 66) && n >= 5 && ubo && a[3] == ubo) {
            RS_REQUIRE(RS_ID(a[4]) && id[a[4]].constant);
            if (id[a[4]].value == 5) {
                RS_REQUIRE(n == 6 && RS_ID(a[5]) && a[1] == pf);
                member = a[4];
            }
        }
        if (op == 103 || op == 104) {
            RS_REQUIRE(n >= 4 && RS_ID(a[3]) && RS_ID(id[a[3]].type) && !id[id[a[3]].type].image);
        }
        if (op == 95) {
            RS_REQUIRE((n == 5 || (n == 7 && a[5] == 2)) && RS_ID(a[3]) && RS_ID(a[4]));
            uint32_t v = id[a[3]].src, type = id[a[3]].type, ct = id[a[4]].type;
            RS_REQUIRE(RS_ID(v) && RS_ID(type) && RS_ID(ct) && id[v].bound && !id[v].set);
            int slot = vkrs_slot(fb, id[v].bind);
            RS_REQUIRE(slot >= 0 && id[type].image && id[type].image == id[ct].coord && ++sites <= 128);
            array |= id[type].image == 3; mask |= 1u << slot;
        }
        p += n;
    }
    RS_REQUIRE(entry && first && ubo && pf && member && f32 && i32 && sites && (array || fb->n > 1));
    RS_REQUIRE(mask == (1u << fb->n) - 1);
    // Verify the layout before using the spare part of the scale array.
    uint32_t ptr = id[id[ubo].type].def;
    RS_REQUIRE(ptr && (w[ptr] & 65535) == 32 && (w[ptr] >> 16) == 4 && RS_ID(w[ptr+3]));
    uint32_t st = w[ptr+3], def = id[st].def;
    RS_REQUIRE(id[st].offset && def && (w[def] & 65535) == 30 && (w[def] >> 16) >= 8 && RS_ID(w[def+7]));
    uint32_t arr = w[def+7], ad = id[arr].def;
    RS_REQUIRE(id[arr].stride && ad && w[ad] == ((4u << 16) | 28) && w[ad+2] == f32 &&
               RS_ID(w[ad+3]) && id[w[ad+3]].constant && id[w[ad+3]].value == 73);
    if (frag) {
        uint32_t fp = id[id[frag].type].def;
        RS_REQUIRE(vec4 && fp && w[fp] == ((4u << 16) | 32) && w[fp+3] == vec4);
        int listed = 0;
        for (unsigned j = 4; j < w[entry] >> 16; j++) listed |= w[entry+j] == frag;
        RS_REQUIRE(listed);
    }

    size_t cap = nw + 160 + sites * 160, z = first;
    o = malloc(cap * sizeof *o); RS_REQUIRE(o);
    memcpy(o, w, first * sizeof *w);
#define RS_EMIT(op, ...) do { const uint32_t words[] = {__VA_ARGS__}; size_t len = sizeof words / sizeof *words; \
    RS_REQUIRE(z + len + 1 <= cap); o[z++] = (uint32_t)((len + 1) << 16) | (op); memcpy(o+z, words, sizeof words); z += len; } while (0)
    if (!boolean) { boolean = next++; RS_EMIT(20, boolean); }
    if (!zero) { zero = next++; RS_EMIT(43, i32, zero, 0); }
    uint32_t one = next++, half = next++, unit = next++, slots[VKRS_FB_MAX];
    RS_EMIT(43, i32, one, 1); RS_EMIT(43, f32, half, 0x3f000000); RS_EMIT(43, f32, unit, 0x3f800000);
    for (unsigned i = 0; i < fb->n; ++i) { slots[i] = next++; RS_EMIT(43, i32, slots[i], VKRS_FIRST_SLOT + i); }
    for (size_t p = first; p < nw;) {
        const uint32_t *a = w+p; unsigned n = *a >> 16, op = *a & 65535;
        uint32_t coord = 0;
        if (op == 95) {
            int slot = vkrs_slot(fb, id[id[a[3]].src].bind);
            RS_REQUIRE(slot >= 0);
            uint32_t addr = next++, scale = next++, active = next++, pos = 0, rt = 0;
            RS_EMIT(65, pf, addr, ubo, member, slots[slot]);
            RS_EMIT(61, f32, scale, addr);
            RS_EMIT(186, boolean, active, scale, unit); // OpFOrdGreaterThan
            if (frag) {
                uint32_t ra = next++; rt = next++; pos = next++;
                RS_EMIT(65, pf, ra, ubo, member, zero); RS_EMIT(61, f32, rt, ra); RS_EMIT(61, vec4, pos, frag);
            }
            coord = a[4];
            for (unsigned axis = 0; axis < 2; axis++) {
                // Retain the sample phase of the physical fragment within its guest pixel.
                uint32_t phase = half;
                if (frag) {
                    uint32_t x = next++, guest = next++, whole = next++, origin = next++; phase = next++;
                    RS_EMIT(81, f32, x, pos, axis); RS_EMIT(136, f32, guest, x, rt);
                    RS_EMIT(110, i32, whole, guest); RS_EMIT(111, f32, origin, whole); RS_EMIT(131, f32, phase, guest, origin);
                }
                uint32_t ix = next++, fx = next++, sub = next++, px = next++, mapped = next++, val = next++, updated = next++;
                RS_EMIT(81, i32, ix, a[4], axis); RS_EMIT(111, f32, fx, ix);
                RS_EMIT(129, f32, sub, fx, phase); RS_EMIT(133, f32, px, sub, scale); RS_EMIT(110, i32, mapped, px);
                RS_EMIT(169, i32, val, active, mapped, ix);
                RS_EMIT(82, id[a[4]].type, updated, val, coord, axis); coord = updated;
            }
        }
        RS_REQUIRE(z+n <= cap); memcpy(o+z, a, n*sizeof *o);
        if (coord) o[z+4] = coord;
        // Only literal slot 0 carries the render target factor. Dynamic texture helper indexes
        // are neutralized, as are constant nonzero entries, to avoid scaling a coordinate twice.
        if ((op == 65 || op == 66) && n == 6 && a[3] == ubo && id[a[4]].value == 5 &&
            (!id[a[5]].constant || id[a[5]].value != 0)) o[z+5] = one;
        z += n; p += n;
    }
    o[3] = next; *out = z; free(id);
    return o;
reject:
    free(id); free(o); return NULL;
#undef RS_ID
#undef RS_REQUIRE
#undef RS_EMIT
}
#endif
