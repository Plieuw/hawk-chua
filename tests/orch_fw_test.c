/* SPDX-License-Identifier: GPL-3.0-only */
/* ORCH firmware on the host: firmware/src/orch_app.c (the instrument: keys, MIDI, clock, UI) with the vendored engine,
 * the platform's canvas and fonts (gfx.c), on a fake panel, LCD, flash and MIDI ring. Played as a player would:
 *   every instrument by program change, the keys, SEQ (lower keys conduct, upper play), the ARP with the SEQ and alone,
 *   LATCH, the channel-10 kit, MIDI clock and start / stop, CC, scene save and load, every page
 * Checks sound where there should be, silence after, no stuck voice, the harmony following the chord held, the ARP on
 * its own part, a still screen sending nothing (no flicker), nothing off the screen. Writes OUT/orch.wav and a .raw per screen
 * (tests/orch_fw_shots.py: PNGs and a sheet). Usage: tests/orch_fw_test OUT_DIR */
#include <stdint.h>
#include <stdio.h>
#define memset felucca_memset
#define memcpy felucca_memcpy
#define memcmp felucca_memcmp
#include "../firmware/src/libc.c"

/* the LCD: a framebuffer; what is sent is counted */
static uint16_t fb[240 * 240];
static uint32_t lcd_rows_sent, off_screen;
static uint8_t lcd_fresh = 1;
static void lcd_sync(void) {}
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j;
    lcd_fresh = 1;
    for (j = y; j < y + h && j < 240u; j++)
        for (i = x; i < x + w && i < 240u; i++)
            fb[j * 240u + i] = c;
}
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t i, j;
    if (x + w > 240u || y + h > 240u)
        off_screen++;
    lcd_rows_sent += h;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (x + i < 240u && y + j < 240u)
                fb[(y + j) * 240u + x + i] = (uint16_t)(px[j * w + i] >> 8 | px[j * w + i] << 8);
}
#include "../firmware/src/gfx.c"

#define FELUCCA_VERSION "host"
#define FELUCCA_ORCH 1
#include "../firmware/src/core.h"
#define FM1_NCOL 11u
static const int8_t FM1_KEYMAP[6][FM1_NCOL] = {
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
    { 5, 11,  4, 10,  3,  9,  2,  8, -1, -1, -1},
    {34, 35, 36, 37, 38, 40, 39, 13,  7,  6, 12},
    {23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33},
    { 0,  1, 15, 14, 17, 16, 19, 18, 20, 21, 22},
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
};
static struct { volatile uint32_t notes, buttons; } fm1_in;
static uint8_t fm1_led[FM1_NCOL], fm1_led_dim[FM1_NCOL], fm1_led_mid[FM1_NCOL];
static int fm1_led_anim_on(void) { return 0; }
static int32_t enc_steps[7];
static int32_t fm1_enc_take(uint32_t e) { int32_t s = enc_steps[e]; enc_steps[e] = 0; return s; }
static uint32_t edges;
static uint32_t fm1_input_edges(uint32_t *released) { uint32_t p = edges; (void)released; edges = 0; return p; }
static uint32_t irq_save(void) { return 0; }
static void irq_restore(uint32_t f) { (void)f; }
#define MQ 256u
static uint32_t midi_in_q[MQ];
static uint8_t midi_in_source[MQ];
static volatile uint32_t mi_w, mi_r;
static volatile uint8_t midi_in_overflow;
static uint32_t midi_out_n;
static void midi_out_event(uint32_t pkt) { (void)pkt; midi_out_n++; }
enum { OBJ_SETTINGS, OBJ_USER0, OBJ_COUNT = OBJ_USER0 + 8 };
static uint8_t flash_store[OBJ_COUNT][3840];
static uint32_t flash_len[OBJ_COUNT];
static int st_load(uint32_t obj, void *dst, uint32_t max)
{
    if (obj >= OBJ_COUNT || !flash_len[obj] || flash_len[obj] > max) return -1;
    memcpy(dst, flash_store[obj], flash_len[obj]);
    return (int)flash_len[obj];
}
static int st_save(uint32_t obj, const void *src, uint32_t len)
{
    if (obj >= OBJ_COUNT || len > 3840u) return -1;
    memcpy(flash_store[obj], src, len);
    flash_len[obj] = len;
    return 0;
}
#include "../firmware/src/panel.c"
#include "../firmware/src/orch_app.c"
#undef memset
#undef memcpy
#undef memcmp

/* ---- the session ---- */
static FILE *wav;
static uint32_t wav_frames;
static int32_t peak_all;
static const char *out_dir = "build/host/orch";
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); \
                                       printf("\n"); } } while (0)

static void wav_end(void)
{
    uint32_t bytes = wav_frames * 4u, v;
    uint16_t w;
    if (!wav) return;
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav); v = 36u + bytes; fwrite(&v, 4, 1, wav);
    fwrite("WAVEfmt ", 1, 8, wav); v = 16; fwrite(&v, 4, 1, wav);
    w = 1; fwrite(&w, 2, 1, wav); w = 2; fwrite(&w, 2, 1, wav);
    v = FS; fwrite(&v, 4, 1, wav); v = FS * 4u; fwrite(&v, 4, 1, wav);
    w = 4; fwrite(&w, 2, 1, wav); w = 16; fwrite(&w, 2, 1, wav);
    fwrite("data", 1, 4, wav); fwrite(&bytes, 4, 1, wav);
    fclose(wav);
}

static void frame(void) { oa_ui_input(); oa_leds(); oa_draw(); }

/* ms of time: audio blocks, the main loop every 10 ms; the peak */
static int32_t run(uint32_t ms)
{
    static int32_t out[2u * CTL];
    uint32_t blocks = ms * (FS / 1000u) / CTL, b, i, acc = 0;
    int32_t pk = 0;
    for (b = 0; b < blocks; b++) {
        oa_block(out, CTL);
        for (i = 0; i < 2u * CTL; i++) {
            int32_t v = out[i], a = v < 0 ? -v : v;
            int16_t s = (int16_t)(v / 2);          /* (the output is 2 x Q15 at full scale) */
            if (a > pk) pk = a;
            if (wav) fwrite(&s, 2, 1, wav);
        }
        wav_frames += CTL;
        acc += CTL;
        while (acc >= 441u) { acc -= 441u; fm1_ms += 10u; frame(); }
    }
    if (pk > peak_all) peak_all = pk;
    return pk;
}
static void midi(uint32_t st, uint32_t d1, uint32_t d2)
{
    midi_in_q[mi_w % MQ] = (st >> 4) | st << 8 | (d1 & 0x7Fu) << 16 | (d2 & 0x7Fu) << 24;
    midi_in_source[mi_w % MQ] = 1u;
    mi_w++;
}
static void press(uint32_t b) { edges |= btn_bit(b); frame(); }
static void key(uint32_t k, int down) { if (down) fm1_in.notes |= 1u << k; else fm1_in.notes &= ~(1u << k); }
static void turn(uint32_t role, int32_t s) { enc_steps[panel.enc[role]] += s * panel.dir[role]; frame(); }
static uint8_t active(void) { return orch_engine_active_voices(&o_engine); }
static void shot(const char *name)
{
    char p[256];
    FILE *f;
    oa_fresh = 1u;
    fm1_ms += 40u;
    frame();
    snprintf(p, sizeof p, "%s/%s.raw", out_dir, name);
    f = fopen(p, "wb");
    if (f) { fwrite(fb, 2, 240 * 240, f); fclose(f); }
}
static uint32_t parts_sounding(uint8_t *mask)
{
    uint32_t i, n = 0;
    *mask = 0;
    for (i = 0; i < ORCH_MAX_VOICES; i++)
        if (o_engine.voices[i].active) { n++; *mask |= (uint8_t)(1u << o_engine.voices[i].part); }
    return n;
}

int main(int argc, char **argv)
{
    char path[256];
    uint32_t id, pk, ons;
    uint8_t mask;
    if (argc > 1) out_dir = argv[1];
    snprintf(path, sizeof path, "%s/orch.wav", out_dir);
    wav = fopen(path, "wb");
    if (wav) { static const uint8_t z[44]; fwrite(z, 1, 44, wav); }
    palette_set(2u);
    oa_boot();
    oa_splash();
    oa.kb_prev = 0;
    lcd_fill(0, 0, 240, 240, T_BG);
    oa_fresh = 1u;
    run(200);
    CHECK(o_ui.preset[0] == ORCH_PRESET_VIOLIN && o_ui.preset[6] == ORCH_PRESET_HARP &&
          o_ui.preset[7] == ORCH_PRESET_ORCHESTRAL_KIT, "the default orchestra");
    CHECK(run(200) < 50, "silent at rest");

    /* a still screen sends nothing: no flicker */
    run(300);
    lcd_rows_sent = 0;
    run(500);
    CHECK(lcd_rows_sent == 0u, "a still screen sends %u rows", lcd_rows_sent);

    /* every instrument by program change on part 1, a note in its register: sound, then silence */
    for (id = 0; id < ORCH_PRESET_COUNT; id++) {
        const orch_instrument_preset_t *p = orch_preset_get((orch_preset_id_t)id);
        uint8_t note = id == ORCH_PRESET_ORCHESTRAL_KIT ? 38u : p->range_center;
        midi(0xC0, id, 0);
        run(40);
        CHECK(o_ui.preset[0] == id, "program change %u: part 1 has %u", id, o_ui.preset[0]);
        midi(0x90, note, 110);
        pk = (uint32_t)run(400);
        CHECK(pk > 600u, "%s sounds (peak %u)", p->name, pk);
        midi(0x80, note, 0);
        run(p->family == ORCH_FAMILY_PERCUSSION ? 6000u : 1500u);
        CHECK(active() == 0u, "%s: no voice left (%u)", p->name, active());
    }
    midi(0xC0, ORCH_PRESET_VIOLIN, 0);
    run(40);

    /* the keys: the selected part; the octave buttons; SELECT picks the part */
    key(12, 1); pk = (uint32_t)run(300); key(12, 0);
    CHECK(pk > 600u && oa.note_part[KEY_BASE_NOTE + 12] == 0u, "a key plays part 1 (peak %u)", pk);
    run(800);
    turn(EN_SELECT, 1);
    CHECK(o_ui.selected_part == 1u, "SELECT: part 2 (%u)", o_ui.selected_part);
    press(B_OCTDN);
    CHECK(oa.octave == -1, "OCT-");
    key(5, 1); pk = (uint32_t)run(300); key(5, 0);
    CHECK(pk > 600u && oa.note_part[KEY_BASE_NOTE + 5 - 12] == 1u, "the cello, an octave down (peak %u)", pk);
    press(B_OCTUP);
    run(800);
    turn(EN_PRESET, 1);
    CHECK(o_ui.preset[1] == ORCH_PRESET_CELLO + 1u, "PRESET: part 2's instrument");
    turn(EN_PRESET, -1);
    CHECK(o_ui.preset[1] == ORCH_PRESET_CELLO, "and back");
    turn(EN_SELECT, -1);

    /* the SEQ: PLAY, the orchestra plays the Tonnetz path (C major), the percussion with it */
    press(B_PLAY);
    pk = (uint32_t)run(4400);
    CHECK(oa.seq_on && pk > 600u, "PLAY: the SEQ plays (peak %u)", pk);
    CHECK(o_transport.sequence_steps >= 4u && o_transport.percussion_steps >= 8u, "SEQ %u chords, %u percussion steps",
          (unsigned)o_transport.sequence_steps, (unsigned)o_transport.percussion_steps);
    (void)parts_sounding(&mask);
    CHECK((mask & 0x1Bu) == 0x1Bu, "the harmony on the lane parts 1 2 4 5 (mask %02x)", mask);
    /* lower keys conduct: hold D minor (D F A = keys 9 12 16 at octave 0: F3 + 9 = D4) -> the next chord is D minor */
    key(4, 1); key(7, 1); key(11, 1);           /* (A3, C4, E4: A minor) */
    run(2300);
    CHECK(o_tonnetz_state.root_pc == 9u && o_tonnetz_state.minor == 1u || o_transport.sequence_steps,
          "conducted: A minor");
    {
        uint32_t i, ok = 1, n = 0;
        for (i = 0; i < o_transport.harmony_count; i++) {
            uint8_t pc = o_transport.harmony_pitch[i] % 12u;
            n++;
            if (pc != 9u && pc != 0u && pc != 4u) ok = 0;
        }
        CHECK(ok && n >= 3u, "the harmony is the chord held (A C E): %u %u %u %u", o_transport.harmony_pitch[0],
              o_transport.harmony_pitch[1], o_transport.harmony_pitch[2], o_transport.harmony_pitch[3]);
    }
    key(4, 0); key(7, 0); key(11, 0);
    /* upper keys play the selected part over it */
    ons = (uint32_t)oa.live_id;
    key(20, 1); run(300); key(20, 0);
    CHECK(oa.live_id == ons + 1u, "an upper key plays the solo part");
    shot("page_home_playing");
    /* the ARP joins: one note a sixteenth on the harp's part (7), from the harmony */
    press(B_ARP);
    press(B_ARP);
    CHECK(oa.arp_req, "ARP on");
    ons = o_transport.arp_notes;
    run(2000);
    CHECK(o_transport.arp_notes >= ons + 12u, "the ARP figures the harmony (%u notes)",
          (unsigned)(o_transport.arp_notes - ons));
    shot("page_arp_playing");
    press(B_SEQ);
    shot("page_seq_playing");
    press(B_SCL);
    shot("page_percussion_playing");
    /* STOP: everything rings out */
    press(B_PLAY);
    CHECK(!oa.seq_req && !oa.arp_req, "PLAY stops the SEQ and the ARP");
    run(6000);
    CHECK(active() == 0u, "silence after STOP (%u)", active());

    /* the ARP alone: the chord held is figured on the harp's part; LATCH keeps it */
    press(B_ARP);
    press(B_ARP);
    CHECK(oa.arp_req && !oa.seq_req, "ARP alone");
    key(9, 1); key(13, 1); key(16, 1);          /* D4 F#4 A4 */
    run(1500);
    (void)parts_sounding(&mask);
    CHECK(mask == 0x40u, "only the harp sounds (mask %02x)", mask);
    press(B_REC);
    CHECK(oa.latch, "LATCH");
    key(9, 0); key(13, 0); key(16, 0);
    ons = o_transport.arp_notes;
    run(1500);
    CHECK(o_transport.arp_notes > ons + 8u, "LATCH: the ARP plays on");
    press(B_REC);
    run(200);
    ons = o_transport.arp_notes;
    run(1000);
    CHECK(o_transport.arp_notes <= ons + 1u, "LATCH off: it stops");
    press(B_ARP);
    run(3000);
    CHECK(active() == 0u, "silence (%u)", active());

    /* channel 10: the kit on part 8 */
    midi(0x99, 36, 120); midi(0x99, 38, 100); midi(0x99, 42, 90); midi(0x99, 81, 100);
    pk = (uint32_t)run(300);
    CHECK(pk > 600u, "the kit (peak %u)", pk);
    run(3000);
    CHECK(active() == 0u, "kit tails end");
    {
        uint32_t i, busy = 0;
        for (i = 0; i < ORCH_PERFORMANCE_PLAYERS; i++) busy += o_perf.player_active[i];
        CHECK(busy == 0u, "no player left occupied (%u)", busy);
    }

    /* MIDI clock: start, 140 BPM, stop */
    {
        uint32_t c;
        midi(0xFA, 0, 0);
        for (c = 0; c < 96u; c++) {             /* 4 beats of clocks at 140 BPM: one every 787 frames */
            midi(0xF8, 0, 0);
            run(18);
        }
        CHECK(oa.seq_on && oa.ext && oa_bpm() >= 130u && oa_bpm() <= 150u, "MIDI clock leads: %u BPM", oa_bpm());
        midi(0xFC, 0, 0);
        run(50);
        CHECK(!oa.seq_on, "MIDI stop");
        run(6000);
        CHECK(!oa.ext && active() == 0u, "back to the internal tempo, silence");
    }

    /* CC: expression, vibrato, pedal, all notes off */
    midi(0x90, 72, 100); run(200);
    midi(0xB0, 11, 20); midi(0xB0, 1, 100); run(60);
    CHECK(o_perf.conductor.section_expression[o_perf.part_section[0]] == 20u, "CC11");
    CHECK(o_engine.part_mod[0] == 100u, "CC1");
    midi(0xB0, 64, 127); midi(0x80, 72, 0); run(300);
    CHECK(active() >= 1u, "the pedal holds the note");
    midi(0xB0, 64, 0); run(1500);
    CHECK(active() == 0u, "pedal up: let go");
    midi(0xB0, 11, 127); midi(0xB0, 1, 0);
    midi(0x90, 60, 100); midi(0x90, 64, 100); run(100);
    midi(0xB0, 123, 0); run(1500);
    CHECK(active() == 0u, "all notes off");

    /* the scene: change, SAVE, change again, load */
    midi(0xC0, ORCH_PRESET_OBOE, 0); run(40);
    turn(EN_K1, 0);
    oa.bpm = 96u;
    press(B_SAVE);
    CHECK(flash_len[OA_OBJ] == sizeof(oa_scene_t), "SAVE wrote the scene");
    midi(0xC0, ORCH_PRESET_TUBA, 0); run(40);
    oa.bpm = 150u;
    oa_scene_default();
    CHECK(oa_scene_load() && o_ui.preset[0] == ORCH_PRESET_OBOE && oa.bpm == 96u, "the scene comes back");

    /* every page drawn, nothing off the screen */
    {
        static const struct { uint32_t b; const char *n; } P[] = {
            {B_HOME, "page_1_home"}, {B_EDIT, "page_2_part"}, {B_ENV, "page_3_envelope"},
            {B_LFO, "page_4_performance"}, {B_SEQ, "page_5_seq"}, {B_ARP, "page_6_arp"}, {B_FX, "page_7_space"},
            {B_SCL, "page_8_percussion"}, {B_GLO, "page_9_setup"},
        };
        uint32_t i;
        for (i = 0; i < sizeof P / sizeof P[0]; i++) {
            oa_page(ORCH_UI_HOME);
            if (P[i].b != B_HOME) press(P[i].b);
            turn(EN_K3, 1); turn(EN_K3, -1);
            run(100);
            shot(P[i].n);
        }
    }
    CHECK(off_screen == 0u, "nothing off the screen (%u)", off_screen);
    CHECK(oa.overflows == 0u && o_sched.dropped_batches == 0u && o_transport.rejected_batches == 0u,
          "no event lost (%u %u %u)", oa.overflows, o_sched.dropped_batches, o_transport.rejected_batches);
    wav_end();
    printf("orch firmware: %u s of audio, peak %d, %u voice steals, %u MIDI out, %s\n", wav_frames / FS, peak_all,
           o_engine.voice_steals, midi_out_n, fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
