/* SPDX-License-Identifier: GPL-3.0-only */
/* LIMINAL basis: the screen, the LEDs, the buttons and the saved settings. Main loop only.
 *
 * Bare on purpose. The screen is one canvas (the design document: no virtual buttons or menus), split in two:
 *   top     LIMINAL and the five zones of the Morphic Keyboard; the ones that are live (today: PITCH) lit
 *   bottom  the last note, the octave, the voices, the second core, the audio load, a status line
 * Buttons: OCT- / OCT+ the octave (both held 5 s: update mode, main.c), SAVE keeps the octave.
 * The knobs are free: the zones get them when they exist. */
#define UI_VERSION FELUCCA_VERSION
#define UI_PALETTE 4u                    /* VIOLET (build/gen/ui_palettes.h) */
#define SET_MAGIC 0x4C494D31u            /* "LIM1" */

static uint8_t fm1_emu;                  /* an emulated FM-1 (a browser's): the main loop paces slower */
static uint8_t ui_force = 1;             /* redraw everything (after the splash, the update screen) */
static char ui_event[24];
static uint32_t ui_event_ms;

static void ui_say(const char *s)        /* the status line, for 2 s */
{
    str_cpy(ui_event, s, sizeof ui_event);
    ui_event_ms = fm1_ms | 1u;
}

static void ui_cat(char *d, uint32_t n, const char *s)
{
    uint32_t i = 0;
    while (i + 1u < n && d[i])
        i++;
    while (i + 1u < n && *s)
        d[i++] = *s++;
    d[i] = 0;
}

static void style_apply(void)
{
    palette_set(UI_PALETTE);
    ui_force = 1;
}

/* ---------------------------------------------------------- settings --- */
typedef struct {
    uint32_t magic;
    int8_t octave;
    uint8_t pad[3];
} settings_t;

static void settings_boot(void)          /* power-on, before the audio */
{
    settings_t s;
    uint32_t f = irq_save();
    flash_ok = fl_id_ok(FL_FAR(fl_jedec_ram)());   /* (either flash chip the FM-1 ships with: fm1_flash.h) */
    if (fl_emulated())
        fm1_emu = 1;
    irq_restore(f);
    if (!flash_ok)
        return;
    memset(&s, 0, sizeof s);
    if (st_load(OBJ_SETTINGS, &s, sizeof s) >= (int)sizeof s && s.magic == SET_MAGIC)
        sys.octave = (int8_t)clamp(s.octave, OCT_MIN, OCT_MAX);
}

static int settings_save(void)           /* 0 = saved */
{
    settings_t s;
    if (!flash_ok)
        return 1;
    memset(&s, 0, sizeof s);
    s.magic = SET_MAGIC;
    s.octave = sys.octave;
    return st_save(OBJ_SETTINGS, &s, sizeof s);
}

/* ------------------------------------------------------------ screen --- */
static const char *const ZONE_NAME[5] = {"PITCH", "TIMBRE", "MOTION", "RHYTHM", "SPACE"};
#define ZONES_LIVE ZONE_PITCH            /* (events.c: the zones that do something today) */

static void note_name(char *b, uint32_t n)
{
    static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    char v[8];
    str_cpy(b, NN[n % 12u], 8);
    fmt_int(v, (int32_t)(n / 12u) - 1);
    ui_cat(b, 8, v);
}

static void draw_top(void)               /* rows 0 .. 115: on a change of everything only */
{
    uint32_t z;
    cv_begin(240, 116, T_BG);
    cv_text(ink_in(&AF_L, "LIMINAL", 240), 14, &AF_L, "LIMINAL", T_THEME);
    cv_text(ink_in(&AF_S, "MORPHIC KEYBOARD  BASIS", 240), 52, &AF_S, "MORPHIC KEYBOARD  BASIS", T_MID);
    for (z = 0; z < 5u; z++) {           /* the five zones: a cell each, the live ones filled */
        int32_t x = 4 + (int32_t)z * 47, live = (ZONES_LIVE >> z) & 1u;
        if (live)
            cv_rect(x, 80, 44, 26, T_SEL);
        else
            cv_frame(x, 80, 44, 26, T_LINE);
        cv_text(x + ink_in(&AF_S, ZONE_NAME[z], 44), 80 + CAP_IN(S, 26), &AF_S, ZONE_NAME[z],
                live ? T_TEXT : T_DIM);
    }
    cv_blit(0, 0);
}

static void draw_bottom(void)            /* rows 116 .. 239: every frame (only the bands that changed go out) */
{
    char b[32], v[12];
    int32_t y = 0;
    cv_begin(240, 124, T_BG);
    cv_rect(0, 0, 240, 1, T_LINE);
    if (sys.last_note < 128u)
        note_name(b, sys.last_note);
    else
        str_cpy(b, "-", sizeof b);
    cv_text(ink_in(&AF_L, b, 240), y + 10, &AF_L, b, sys.voices ? T_ACCENT : T_TEXT);
    str_cpy(b, "OCT ", sizeof b);
    if (sys.octave > 0)
        ui_cat(b, sizeof b, "+");
    fmt_int(v, sys.octave); ui_cat(b, sizeof b, v);
    ui_cat(b, sizeof b, "   VOICES ");
    fmt_int(v, sys.voices); ui_cat(b, sizeof b, v);
    ui_cat(b, sizeof b, "/");
    fmt_int(v, NVOICE); ui_cat(b, sizeof b, v);
    cv_text(ink_in(&AF_M, b, 240), y + 48, &AF_M, b, T_TEXT);
#if FELUCCA_CPU2
    str_cpy(b, fm1_c1_on ? "CORE 2 ON" : sys.cpu2 ? "CORE 2 WAIT" : "CORE 2 OFF", sizeof b);
#else
    str_cpy(b, "CORE 2 NOT BUILT", sizeof b);
#endif
    ui_cat(b, sizeof b, "   CPU ");
    fmt_int(v, (int32_t)(sys.cpu_q8 * 100u / 256u)); ui_cat(b, sizeof b, v);
    ui_cat(b, sizeof b, "%");
    cv_text(ink_in(&AF_S, b, 240), y + 74, &AF_S, b, T_MID);
    if (ui_event_ms && fm1_ms - ui_event_ms < 2000u)
        str_cpy(b, ui_event, sizeof b);
    else {
        ui_event_ms = 0;
        str_cpy(b, UI_VERSION, sizeof b);
    }
    cv_text(ink_in(&AF_S, b, 240), y + 98, &AF_S, b, ui_event_ms ? T_THEME : T_DIM);
    cv_blit(0, 116);
}

static void ui_draw(void)
{
    static uint32_t last;
    if (ui_force) {
        ui_force = 0;
        lcd_fill(0, 0, 240, 240, T_BG);
        draw_top();
        last = fm1_ms - 1000u;
    }
    if (fm1_ms - last < 33u)             /* (~30 frames/s is plenty for this) */
        return;
    last = fm1_ms;
    draw_bottom();
}

static void draw_splash(void)
{
    lcd_fill(0, 0, 240, 240, T_BG);
    draw_text_box(0, 84, 240, &AF_L, "LIMINAL", T_THEME, 1);
    draw_text_box(0, 128, 240, &AF_S, "FM-1  /  FELUCCA BASIS", T_MID, 1);
    draw_text_box(0, 216, 240, &AF_S, UI_VERSION, T_DIM, 1);
}

/* -------------------------------------------------------------- LEDs --- */
/* The picture is built off-line and written one byte per column (clearing and relighting would let the 10 kHz scan
 * catch the dark gap and flicker). Every LED glows dim (fm1_led_dim), lit while pressed. */
static void led_on(uint8_t *nl, uint32_t id)            /* matrix id: button 0..13, note key 14..40 */
{
    uint32_t p, r;
    for (p = 0; p < FM1_NCOL; p++)
        for (r = 1; r < 5u; r++)
            if (FM1_KEYMAP[r][p] == (int8_t)id)
                nl[p] |= (uint8_t)(1u << r);
}

static void ui_leds(void)
{
    uint8_t nl[FM1_NCOL];
    uint32_t i, notes = fm1_in.notes, btns = fm1_in.buttons;
    if (fm1_led_anim_on())                               /* the power-on sweep still runs (hal/fm1_led_anim.h) */
        return;
    memset(nl, 0, sizeof nl);
    for (i = 0; i < NKEYS; i++)
        if ((notes >> i) & 1u)
            led_on(nl, 14u + i);
    for (i = 0; i < 14u; i++)
        if ((btns >> i) & 1u)
            led_on(nl, i);
    if (sys.octave < 0)
        led_on(nl, panel.btn[B_OCTDN]);
    if (sys.octave > 0)
        led_on(nl, panel.btn[B_OCTUP]);
    led_on(nl, panel.btn[B_HOME]);
#if FELUCCA_CPU2
    if (fm1_c1_on)                                       /* PLAY's green: the second core is working */
        nl[LED_PLAY_GREEN_COL] |= (uint8_t)(1u << LED_PLAY_GREEN_ROW);
#endif
    for (i = 0; i < FM1_NCOL; i++) {
        fm1_led[i] = nl[i];
        fm1_led_mid[i] = 0;
    }
}

static void ui_leds_init(void)                           /* the idle glow under every LED */
{
    uint8_t nl[FM1_NCOL];
    uint32_t i;
    memset(nl, 0, sizeof nl);
    for (i = 0; i < 14u + NKEYS; i++)
        led_on(nl, i);
    for (i = 0; i < FM1_NCOL; i++)
        fm1_led_dim[i] = nl[i];
}

/* ------------------------------------------------------------- input --- */
static void ui_input(void)
{
    uint32_t pressed = fm1_input_edges(0) | rm_btn;
    uint32_t e;
    rm_btn = 0;
    for (e = 0; e < NE; e++)                             /* (the knobs: not used yet; their turns dropped) */
        (void)panel_enc(e);
    if (pressed & btn_bit(B_OCTDN) && sys.octave > OCT_MIN)
        sys.octave--;
    if (pressed & btn_bit(B_OCTUP) && sys.octave < OCT_MAX)
        sys.octave++;
    if (pressed & btn_bit(B_SAVE))
        ui_say(!settings_save() ? "SAVED" : flash_ok ? "SAVE FAILED" : "NO FLASH");
}
