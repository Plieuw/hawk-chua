/* SPDX-License-Identifier: GPL-3.0-only */
/* ORCH firmware on the host: the browser version's sources (web/emu/emu.c: synth.c, keys.c, ui.c, the ORCH adapter
 * and engine) compiled natively with FELUCCA_ORCH=1, played through the panel and MIDI as a player would:
 *   keys on every instrument, the SEQ with a held chord, the ARP, channel-10 kit, program change, CC, all notes off
 * Checks: sound where there should be, silence after, no stuck voice, nothing off the screen; writes
 *   OUT/orch.wav   the whole session, to listen to
 *   OUT/page_N.raw every ORCH page (240 x 240 RGB565; tests/ui_shot.py-style PNGs by tests/orch_fw_shots.py)
 *   tests/orch_fw_test OUT_DIR */
#define FELUCCA_ORCH 1
#include <stdio.h>
#define memset felucca_memset                       /* (libc.c's own, as tests/ui_shot.c) */
#define memcpy felucca_memcpy
#define memcmp felucca_memcmp
#define js_store orch_test_js_store
#include "../web/emu/emu.c"
#undef memset
#undef memcpy
#undef memcmp
void orch_test_js_store(uint32_t obj, const void *p, uint32_t n) { (void)obj; (void)p; (void)n; }

static FILE *wav;
static uint32_t wav_frames;
static int32_t peak_q15;
static const char *out_dir = "build/host/orch";

static void wav_start(const char *path)
{
    static const uint8_t hdr[44] = {0};
    wav = fopen(path, "wb");
    if (wav) fwrite(hdr, 1, 44, wav);
}
static void wav_end(void)
{
    uint32_t bytes = wav_frames * 4u, v;
    if (!wav) return;
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav); v = 36u + bytes; fwrite(&v, 4, 1, wav);
    fwrite("WAVEfmt ", 1, 8, wav); v = 16; fwrite(&v, 4, 1, wav);
    { uint16_t f = 1, ch = 2; fwrite(&f, 2, 1, wav); fwrite(&ch, 2, 1, wav); }
    v = FS; fwrite(&v, 4, 1, wav); v = FS * 4u; fwrite(&v, 4, 1, wav);
    { uint16_t ba = 4, bits = 16; fwrite(&ba, 2, 1, wav); fwrite(&bits, 2, 1, wav); }
    fwrite("data", 1, 4, wav); fwrite(&bytes, 4, 1, wav);
    fclose(wav);
}
/* run ms of time: audio blocks, a UI frame every 20 ms; the peak of what came out */
static int32_t run(uint32_t ms)
{
    uint32_t blocks = ms * (FS / 1000u) / CTL, b, i;
    int32_t pk = 0;
    for (b = 0; b < blocks; b++) {
        emu_render(1);
        for (i = 0; i < 2u * CTL; i++) {
            int32_t v = abuf[i], a = v < 0 ? -v : v;
            int16_t s = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            if (a > pk) pk = a;
            if (wav) fwrite(&s, 2, 1, wav);
        }
        wav_frames += CTL;
        if (b % 28u == 0u) emu_frame();
    }
    if (pk > peak_q15) peak_q15 = pk;
    return pk;
}
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void press(uint32_t b) { emu_button(b, 1); emu_frame(); emu_button(b, 0); emu_frame(); }
static void midi(uint32_t st, uint32_t d1, uint32_t d2) { emu_midi(st, d1, d2); }

static void shot(const char *name)
{
    char p[256];
    FILE *f;
    ui_force = 1;
    emu_frame();
    snprintf(p, sizeof p, "%s/%s.raw", out_dir, name);
    f = fopen(p, "wb");
    if (f) { fwrite(fb, 2, 240 * 240, f); fclose(f); }
}

int main(int argc, char **argv)
{
    char path[256];
    uint32_t id, pk;
    if (argc > 1) out_dir = argv[1];
    snprintf(path, sizeof path, "%s/orch.wav", out_dir);
    wav_start(path);
    emu_init();
    emu_master(4095);
    run(100);
    CHECK(o_ui.preset[0] == ORCH_PRESET_VIOLIN && o_ui.preset[7] == ORCH_PRESET_ORCHESTRAL_KIT, "default scene");
    CHECK(run(200) < 50, "silent at rest");

    /* every instrument on part 1 through MIDI (channel 1), a note in its register, then off: sound, then silence */
    for (id = 0; id < ORCH_PRESET_COUNT; id++) {
        const orch_instrument_preset_t *p = orch_preset_get((orch_preset_id_t)id);
        uint8_t note = id == ORCH_PRESET_ORCHESTRAL_KIT ? 38u : p->range_center;
        midi(0xC0, id, 0);                       /* program change: the instrument (part 1 silent: at once) */
        run(30);
        CHECK(o_ui.preset[0] == id, "program change %u -> part 1 has %u", id, o_ui.preset[0]);
        midi(0x90, note, 110);
        pk = (uint32_t)run(350);
        CHECK(pk > 600u, "%s sounds (peak %u)", p->name, pk);
        midi(0x80, note, 0);
        run(id >= ORCH_PRESET_TIMPANI && id != ORCH_PRESET_ENGLISH_HORN && id != ORCH_PRESET_BASS_CLARINET &&
            id != ORCH_PRESET_CONTRABASSOON && id != ORCH_PRESET_BASS_TROMBONE ? 5500u : 1500u);
        CHECK(o_engine_active() == 0u, "%s: no voice left after its tail (%u)", p->name, o_engine_active());
    }
    midi(0xC0, ORCH_PRESET_VIOLIN, 0);
    run(30);

    /* the panel's keys play the selected part; the selected part is switched with knob 1 on HOME */
    emu_key(12, 1); pk = (uint32_t)run(300); emu_key(12, 0);
    CHECK(pk > 600u, "a key plays part 1 (peak %u)", pk);
    run(800);
    emu_turn(EN_K1, 1); emu_frame();             /* part 2: cello */
    CHECK(o_ui.selected_part == 1u, "knob 1 selects part 2 (%u)", o_ui.selected_part);
    emu_key(0, 1); pk = (uint32_t)run(300); emu_key(0, 0);
    CHECK(pk > 600u, "a key plays the cello (peak %u)", pk);
    CHECK(o_perf.part_family[1] == ORCH_FAMILY_STRINGS, "cello part");
    run(800);
    emu_turn(EN_PRESET, 1); emu_frame();         /* the big knob: part 2's instrument */
    CHECK(o_ui.preset[1] != ORCH_PRESET_CELLO, "PRESET knob changes part 2's instrument");
    emu_turn(EN_PRESET, -1); emu_frame();
    CHECK(o_ui.preset[1] == ORCH_PRESET_CELLO, "and back");
    emu_turn(EN_K1, -1); emu_frame();

    /* a held key while the instrument changes: it waits, then comes */
    emu_key(12, 1); run(200);
    emu_turn(EN_PRESET, 2); emu_frame();
    CHECK(o_ui.preset[0] == ORCH_PRESET_VIOLIN && (o_ui.pending_preset_mask & 1u), "change waits while sounding");
    emu_key(12, 0); run(1500); emu_frame();
    CHECK(o_ui.preset[0] == ORCH_PRESET_CELLO && !(o_ui.pending_preset_mask & 1u), "then applied (%u)", o_ui.preset[0]);
    emu_turn(EN_PRESET, -2); emu_frame(); run(50); emu_frame();
    CHECK(o_ui.preset[0] == ORCH_PRESET_VIOLIN, "violin again");

    /* channel 10: the kit on part 8 */
    midi(0x99, 36, 120); midi(0x99, 38, 110); midi(0x99, 81, 100);
    pk = (uint32_t)run(250);
    CHECK(pk > 600u, "kit sounds (peak %u)", pk);
    midi(0x89, 36, 0); midi(0x89, 38, 0); midi(0x89, 81, 0);
    run(3000);
    CHECK(o_engine_active() == 0u, "kit tails end (%u)", o_engine_active());

    /* the SEQ: hold C minor, PLAY: the orchestra plays the Tonnetz walk, with the percussion table */
    press(B_SEQ);
    CHECK(sys.page == 9u, "SEQ page (%u)", sys.page);
    CHECK(sys.k_on, "SEQ runs when opened");
    shot("page_seq_idle");
    emu_key(7, 1); emu_key(10, 1); emu_key(14, 1);   /* (C, Eb, G at octave 0: keys 7, 10, 14 from F3) */
    run(60);
    CHECK(o_tonnetz_state.minor == 1u && o_tonnetz_state.root_pc == 0u, "key from the chord: %u%s",
          o_tonnetz_state.root_pc, o_tonnetz_state.minor ? "m" : "");
    pk = (uint32_t)run(6000);
    CHECK(pk > 600u, "SEQ plays (peak %u)", pk);
    CHECK(o_transport.sequence_steps >= 4u, "SEQ steps %u", o_transport.sequence_steps);
    CHECK(o_transport.percussion_steps >= 4u, "percussion steps %u", o_transport.percussion_steps);
    shot("page_seq_playing");
    /* + the chord ARP */
    press(B_ARP);                                /* (the SEQ playing: the ARP joins at once) */
    CHECK(sys.arp_on && sys.k_on, "ARP joins the SEQ");
    run(4000);
    CHECK(o_transport.arp_chords >= 1u, "chord ARP runs (%u)", o_transport.arp_chords);
    shot("page_arp_playing");
    emu_key(7, 0); emu_key(10, 0); emu_key(14, 0);
    press(B_HOME);
    press(B_PLAY);                               /* (elsewhere: what runs stops) */
    CHECK(!sys.k_on && !sys.arp_on, "PLAY stops both");
    run(6000);
    CHECK(o_engine_active() == 0u, "silence after SEQ stops (%u voices)", o_engine_active());
    for (id = 0; id < ORCH_MAX_VOICES; id++)
        if (o_engine.voices[id].active)
            printf("  voice %u: part %u pitch %u stage %u note %x\n", id, o_engine.voices[id].part,
                   o_engine.voices[id].pitch, o_engine.voices[id].stage, o_engine.voices[id].note_id);
    CHECK(run(500) < 50, "and quiet");

    /* the ARP alone: the held keys arpeggiated on the selected part */
    {
        uint32_t ons = o_ons;
        press(B_ARP);
        CHECK(sys.arp_on && !sys.k_on, "ARP alone");
        emu_key(7, 1); emu_key(11, 1); emu_key(14, 1);
        pk = (uint32_t)run(3000);
        CHECK(pk > 600u && o_ons > ons + 6u, "ARP plays the held keys (%u notes, peak %u)", o_ons - ons, pk);
        emu_key(7, 0); emu_key(11, 0); emu_key(14, 0);
        run(100);
        press(B_PLAY);
        CHECK(!sys.arp_on, "ARP stops");
        press(B_ARP);                            /* (back HOME) */
        if (sys.arp_on) press(B_PLAY);
        run(4000);
        CHECK(o_engine_active() == 0u, "silence after the ARP (%u)", o_engine_active());
    }

    /* every ORCH page drawn, nothing off the screen */
    {
        static const struct { uint32_t b; const char *n; } P[] = {
            {B_HOME, "page_home"}, {B_EDIT, "page_part"}, {B_ENV, "page_envelope"}, {B_LFO, "page_performance"},
            {B_SEQ, "page_seq"}, {B_ARP, "page_arp"}, {B_FX, "page_space"}, {B_SCL, "page_percussion"},
        };
        uint32_t i;
        for (i = 0; i < sizeof P / sizeof P[0]; i++) {
            sys.page = 0; ui_force = 1; emu_frame();
            if (P[i].b != B_HOME) press(P[i].b);
            emu_key(12, 1); run(200);
            shot(P[i].n);
            emu_key(12, 0); run(600);
            CHECK(orch_ui_is_page(sys.page), "%s is an ORCH page (%u)", P[i].n, sys.page);
        }
    }

    /* MIDI CC: expression and all notes off */
    midi(0x90, 72, 100); run(200);
    midi(0xB0, 11, 20); run(60);
    CHECK(o_perf.conductor.section_expression[o_perf.part_section[0]] == 20u, "CC11 -> section expression (%u)",
          o_perf.conductor.section_expression[o_perf.part_section[0]]);
    midi(0xB0, 11, 127);
    midi(0xB0, 123, 0); run(1500);
    CHECK(o_engine_active() == 0u, "all notes off");
    CHECK(o_overflows == 0u && o_sched.dropped_batches == 0u, "no event lost (%u, %u)", o_overflows,
          o_sched.dropped_batches);
    wav_end();
    printf("orch firmware: %u s of audio, peak %d, %u voice steals, %s\n", wav_frames / FS, peak_q15,
           o_engine.voice_steals, fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
