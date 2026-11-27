#define main ui_shot_main
#include <math.h>
#include "ui_shot.c"
#undef main
/* ZIPPER: a held chord while one value moves fast (as a CC or a knob turned quickly: a step every ~1.5 ms through its
 * whole range and back, and jumps between two values every 40 ms), the high band's share of the sound (its second
 * difference against its level) against the most that value has held still (at 0, 32, 64, 96, 127), dB. Zipper noise:
 * much more while it moves than at any value it moves through (tests/zipper_scan.c; not in the run: a tool) */
enum { PV_SYS, PV_VOL, PV_EXPR, PV_PAN, PV_MASTER };
typedef struct { const char *name; volatile uint8_t *p; int kind, fx, sh; } zpar_t;
static const zpar_t ZP[] = {
    {"CHAOS", &sys.chaos, PV_SYS, 0, 0}, {"SHAPE", &sys.shape, PV_SYS, 0, 0}, {"OUTPUT", &sys.output, PV_SYS, 0, 0},
    {"RING", &sys.ring, PV_SYS, 0, 0}, {"SUSTAIN", &sys.sustain, PV_SYS, 0, 0},
    {"FX STRUCT", &sys.fx_struct, PV_SYS, 1, 0}, {"FX BRIGHT", &sys.fx_bright, PV_SYS, 1, 0},
    {"FX DAMP", &sys.fx_damp, PV_SYS, 1, 0}, {"FX POS", &sys.fx_pos, PV_SYS, 1, 0}, {"SCREAM", &sys.scream, PV_SYS, 1, 0},
    {"FX MIX", &sys.fx_mix, PV_SYS, 1, 0},
    {"SP SIZE", &sys.sh_size, PV_SYS, 0, 1}, {"SP DECAY", &sys.sh_decay, PV_SYS, 0, 1},
    {"SP SHIMMER", &sys.sh_shimmer, PV_SYS, 0, 1}, {"SP TONE", &sys.sh_tone, PV_SYS, 0, 1}, {"SP MIX", &sys.sh_mix, PV_SYS, 0, 1},
    {"MFX RATE", &sys.mfx_rate, PV_SYS, 0, 0}, {"MFX SLEW", &sys.mfx_slew, PV_SYS, 0, 0},
    {"MFX RECT", &sys.mfx_rect, PV_SYS, 0, 0}, {"MFX MIX", &sys.mfx_mix, PV_SYS, 0, 0},
    {"WHEEL", &sys.mw, PV_SYS, 0, 0},
    {"CC7 VOL", 0, PV_VOL, 0, 0}, {"CC11 EXPR", 0, PV_EXPR, 0, 0}, {"CC10 PAN", 0, PV_PAN, 0, 0}, {"MASTER", 0, PV_MASTER, 0, 0},
};
static void zset(const zpar_t *z, uint32_t v)
{
    switch (z->kind) {
    case PV_SYS: *z->p = (uint8_t)v; break;
    case PV_VOL: mcc.vol = (uint8_t)v; break;
    case PV_EXPR: mcc.expr = (uint8_t)v; break;
    case PV_PAN: mcc.pan = (uint8_t)v; break;
    default: sys.master_q12 = (uint16_t)(v * 4095u / 127u); break;
    }
}
/* the high band's share: sum of the second difference squared over the sum of the signal squared, both channels */
static double hf_e, lv_e, zl[2][2], hf_w, hf_pk;   /* (and the most in 2 blocks: a step's click) */
static uint32_t nb;
static void meas(void)
{
    uint32_t k, c;
    if (nb++ % 2u == 0u) {
        hf_pk = hf_w > hf_pk ? hf_w : hf_pk;
        hf_w = 0;
    }
    for (k = 0; k < CTL; k++)
        for (c = 0; c < 2; c++) {
            double x = abuf_[2 * k + c] / 32768.0, d = x - 2 * zl[c][0] + zl[c][1];
            zl[c][1] = zl[c][0];
            zl[c][0] = x;
            hf_e += d * d;
            hf_w += d * d;
            lv_e += x * x;
        }
}
static void start(uint32_t p, const zpar_t *z, uint32_t v)
{
    uint32_t b;
    synth_kill();
    preset_load(p);
    sys.master_q12 = 4095; sys.lvl_match = 0; synth_pgain[0] = 4096;
    mcc.vol = 100; mcc.expr = 127; mcc.pan = 64;
    if (z->fx && !sys.fx_mix) sys.fx_mix = 64;
    if (z->sh && !sys.sh_mix) sys.sh_mix = 64;
    if (!strcmp(z->name, "WHEEL")) { sys.mw_depth = 127; }
    zset(z, v);
    synth_note_on(48, 100);
    synth_note_on(55, 100);
    synth_note_on(60, 100);
    for (b = 0; b < 600u * FS / 1000u / CTL; b++) synth_render(abuf_, CTL);
    hf_e = lv_e = hf_w = hf_pk = 0;
    nb = 0;
    memset(zl, 0, sizeof zl);
}
static double ratio(void) { return lv_e > 1e-9 ? hf_e / lv_e : 0; }
static double pkr(void) { return lv_e > 1e-9 ? hf_pk / (lv_e / (nb * CTL)) : 0; }   /* the loudest 2 blocks' high band */
int main(int argc, char **argv)
{
    uint32_t presets[] = {0, 5, 17, 40, 77, 130, 200, 300}, np = sizeof presets / sizeof presets[0], zi, pi, b, v;
    const char *only = argc > 1 ? argv[1] : 0;
    palette_set(UI_PALETTE);
    for (zi = 0; zi < sizeof ZP / sizeof ZP[0]; zi++) {
        const zpar_t *z = &ZP[zi];
        double worst_s = -99, worst_j = -99, worst_k = -99;
        uint32_t wp_k = 0;
        uint32_t wp_s = 0, wp_j = 0;
        if (only && !strstr(z->name, only)) continue;
        for (pi = 0; pi < np; pi++) {
            uint32_t p = presets[pi] % NPRESETS;
            double st = 0, sk = 0, sw, jp, kp;
            for (v = 0; v <= 128u; v += 32u) {   /* held still */
                start(p, z, v > 127u ? 127u : v);
                for (b = 0; b < 1000u * FS / 1000u / CTL; b++) { synth_render(abuf_, CTL); meas(); }
                if (lv_e > 1e-6 && ratio() > st) st = ratio();
                if (lv_e > 1e-6 && pkr() > sk) sk = pkr();
            }
            if (st <= 0) continue;
            start(p, z, 0);                      /* swept: a step every 2 blocks (~1.45 ms), up and down */
            for (b = 0; b < 1000u * FS / 1000u / CTL; b++) {
                uint32_t t = (b / 2u) % 254u;
                zset(z, t < 127u ? t : 253u - t);
                synth_render(abuf_, CTL);
                meas();
            }
            sw = 10 * log10(ratio() / st + 1e-12);
            start(p, z, 30);                     /* jumps: 30 <-> 100 every 40 ms */
            for (b = 0; b < 1000u * FS / 1000u / CTL; b++) {
                zset(z, (b / 55u) & 1u ? 100u : 30u);
                synth_render(abuf_, CTL);
                meas();
            }
            jp = 10 * log10(ratio() / st + 1e-12);
            kp = 10 * log10(pkr() / sk + 1e-12);
            if (sw > worst_s) worst_s = sw, wp_s = p;
            if (jp > worst_j) worst_j = jp, wp_j = p;
            if (kp > worst_k) worst_k = kp, wp_k = p;
        }
        printf("%-11s sweep %+5.1f dB (%3u)  jumps %+5.1f dB (%3u)  jump click %+5.1f dB (%3u %s)\n", z->name, worst_s, wp_s,
               worst_j, wp_j, worst_k, wp_k, PRESETS[wp_k].name);
        fflush(stdout);
    }
    return 0;
}
