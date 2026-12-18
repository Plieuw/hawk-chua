/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* ORCH's pages on the FM-1: ORCH's own eight-page model and 240 x 124 renderer (orch/orch_ui.c), drawn into this
 * firmware's canvas between the title and the four knobs. Included by ui.c (FELUCCA_ORCH=1); main loop only.
 *
 *   button   page                         knobs 1 2 3 4
 *   HOME     HOME: the orchestra           part, instrument, pan, section
 *   EDIT     PART                          part, section, lane low, lane high
 *   ENV      ENVELOPE                      attack, decay, sustain, release
 *   LFO      PERFORMANCE                   CC11 section, CC2, phrase depth, dynamics
 *   SEQ      TONNETZ / SEQ                 root, P L R HOLD, velocity, gate
 *   ARP      ARP                           pattern, rate, octaves, gate
 *   FX       SPACE (the shared room)       room, decay, damping, wet  (SELECT: the section sends)
 *   SCL      PERCUSSION (channel 10 kit)   pattern, subdivision, gate, swing
 *
 *   PRESET (the big knob)  the selected part's instrument, on every ORCH page
 *   SELECT                 SEQ: the step; PERCUSSION: the step; SPACE: room / sends; else the part
 *   ALGO                   SEQ: the lane (click right: the lane on this step on / off); PERCUSSION: hit 1 on / off;
 *                          else the part
 * Everything that changes the orchestra runs under irq_save: the audio interrupt sees it whole. */
#if FELUCCA_ORCH

static int32_t ui_enc(uint32_t role);              /* (ui.c, further down the same unit) */

static int orch_ui_is_page(uint32_t p)
{
    return p == 0u || p == 11u || p == 1u || p == 8u || p == 9u || p == 6u || p == 18u || p == 2u || p == 10u;
}

static orch_ui_page_t orch_ui_page_of(uint32_t p)
{
    switch (p) {
    case 11u: return ORCH_UI_PART;
    case 1u: return ORCH_UI_ENVELOPE;
    case 8u: return ORCH_UI_PERFORMANCE;
    case 9u: return ORCH_UI_SEQUENCE;
    case 6u: case 18u: return ORCH_UI_ARP;
    case 2u: return ORCH_UI_SPACE;
    case 10u: return ORCH_UI_PERCUSSION;
    default: return ORCH_UI_HOME;
    }
}

static const char *orch_ui_title(uint32_t p)
{
    switch (orch_ui_page_of(p)) {
    case ORCH_UI_PART: return "PART";
    case ORCH_UI_ENVELOPE: return "ENVELOPE";
    case ORCH_UI_PERFORMANCE: return "PERFORMANCE";
    case ORCH_UI_SEQUENCE: return "TONNETZ SEQ";
    case ORCH_UI_ARP: return "ARP";
    case ORCH_UI_SPACE: return "SPACE";
    case ORCH_UI_PERCUSSION: return "PERCUSSION";
    default: return "ORCH";
    }
}

static void orch_ui_say_part(void)
{
    char t[40];
    str_cpy(t, "PART ", sizeof t);
    { char n[4]; fmt_int(n, (int32_t)o_ui.selected_part + 1); ui_cat(t, sizeof t, n); }
    ui_cat(t, sizeof t, " ");
    ui_cat(t, sizeof t, orch_preset_get((orch_preset_id_t)o_ui.preset[o_ui.selected_part])->name);
    ui_say(t);
}

static void orch_ui_part_turn(int32_t d)
{
    o_ui.selected_part = (uint8_t)((o_ui.selected_part + ORCH_MAX_PARTS * 4u + (uint32_t)d) % ORCH_MAX_PARTS);
    orch_ui_say_part();
}

static int orch_ui_control_page(void)               /* ui.c's ui_input: 1 = an ORCH page, its knobs taken here */
{
    static const uint8_t KN[4] = {EN_K1, EN_K2, EN_K3, EN_K4};
    int32_t d;
    uint32_t i, f;
    if (!orch_ui_is_page(sys.page))
        return 0;
    f = irq_save();
    o_ui.page = orch_ui_page_of(sys.page);
    for (i = 0; i < 4u; i++)
        if ((d = ui_enc(KN[i])) != 0) {
            if (orch_ui_adjust_encoder(&o_ui, (uint8_t)i, (int16_t)d)) {
                ui_hot = (uint8_t)i;
                ui_hot_ms = fm1_ms;
            }
            ui_force = 1;
        }
    if ((d = ui_enc(EN_PRESET)) != 0) {             /* the instrument, from any ORCH page */
        orch_ui_page_t pg = o_ui.page;
        o_ui.page = ORCH_UI_HOME;
        (void)orch_ui_adjust_encoder(&o_ui, 1u, (int16_t)d);
        o_ui.page = pg;
        irq_restore(f);
        {
            char t[40];
            uint8_t part = o_ui.selected_part, pend = (uint8_t)((o_ui.pending_preset_mask >> part) & 1u);
            str_cpy(t, pend ? "NEXT: " : "", sizeof t);
            ui_cat(t, sizeof t, orch_preset_get((orch_preset_id_t)(pend ? o_ui.pending_preset[part] :
                                                                   o_ui.preset[part]))->name);
            ui_say(t);
        }
        f = irq_save();
        ui_force = 1;
    }
    if ((d = ui_enc(EN_SELECT)) != 0) {
        if (o_ui.page == ORCH_UI_SEQUENCE)
            orch_ui_select_step(&o_ui, (uint8_t)((o_ui.selected_step + o_tonnetz.step_count * 4u + (uint32_t)d) %
                                                 (o_tonnetz.step_count ? o_tonnetz.step_count : 1u)));
        else if (o_ui.page == ORCH_UI_PERCUSSION)
            orch_ui_select_percussion_step(&o_ui, (uint8_t)((o_ui.selected_percussion_step + 64u + (uint32_t)d) % 16u));
        else if (o_ui.page == ORCH_UI_SPACE)
            orch_ui_toggle_space_focus(&o_ui);
        else
            orch_ui_part_turn(d);
        ui_force = 1;
    }
    if ((d = ui_enc(EN_ALGO)) != 0) {
        if (o_ui.page == ORCH_UI_SEQUENCE) {
            if (d > 0 && (fm1_in.buttons & btn_bit(B_SEQ)))   /* (SEQ held + ALGO right: the lane on / off here) */
                (void)orch_ui_toggle_step_lane(&o_ui);
            else
                o_ui.selected_lane = (uint8_t)((o_ui.selected_lane + ORCH_TONNETZ_LANES * 4u + (uint32_t)d) %
                                               ORCH_TONNETZ_LANES);
        } else if (o_ui.page == ORCH_UI_PERCUSSION)
            (void)orch_ui_toggle_percussion_hit(&o_ui, (uint8_t)(d > 0 ? 0u : 1u));
        else
            orch_ui_part_turn(d);
        ui_force = 1;
    }
    irq_restore(f);
    return 1;
}

/* the renderer's colours to the UI STYLE's */
static uint16_t orch_ui_col(uint16_t c)
{
    switch (c) {
    case UI_BG: return T_BG;
    case UI_PANEL: return T_SURF;
    case UI_GOLD: return T_THEME;
    case UI_IVORY: return T_TEXT;
    case UI_DIM: return T_MID;
    default: return c;
    }
}
static void orch_ui_fill_cb(void *c, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t col)
{
    (void)c;
    cv_rect(x, y, w, h, orch_ui_col(col));
}
static void orch_ui_line_cb(void *c, uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t col)
{
    (void)c;
    cv_line(x1, y1, x2, y2, orch_ui_col(col));
}
static void orch_ui_text_cb(void *c, uint16_t x, uint16_t y, const char *s, uint16_t col)
{
    (void)c;
    cv_text(x, (int32_t)y - 2, &AF_S, s, orch_ui_col(col));   /* (the font's line is 15 px: its cap from row 3) */
}

static void orch_ui_knobs(const orch_ui_snapshot_t *s)   /* the four knobs' names and values */
{
    static const char *const L[8][4] = {
        {"PART", "INSTR", "PAN", "SECTION"}, {"PART", "SECTION", "LOW", "HIGH"},
        {"ATTACK", "DECAY", "SUSTAIN", "RELEASE"}, {"CC11", "CC2", "PHRASE", "DYNAMIC"},
        {"ROOT", "MOVE", "VELO", "GATE"}, {"PATTERN", "RATE", "OCT", "GATE"},
        {"ROOM", "DECAY", "DAMP", "WET"}, {"PATTERN", "DIV", "GATE", "SWING"},
    };
    static const char *const SEND[4] = {"BASS", "CELLO", "VIOLA", "VIOLIN"};
    static const char *const PC[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    static const char *const MV[4] = {"HOLD", "P", "L", "R"};
    char v[4][12];
    uint32_t i, pg = (uint32_t)s->page < 8u ? (uint32_t)s->page : 0u;
    int32_t val[4] = {0, 0, 0, 0};
    for (i = 0; i < 4u; i++)
        v[i][0] = 0;
    switch (s->page) {
    case ORCH_UI_HOME:
        val[0] = s->selected_part + 1; str_cpy(v[1], orch_preset_short_name((orch_preset_id_t)s->preset), 12);
        val[2] = s->pan; val[3] = s->section + 1; break;
    case ORCH_UI_PART: val[0] = s->selected_part + 1; val[1] = s->section + 1; val[2] = s->range_low; val[3] = s->range_high; break;
    case ORCH_UI_ENVELOPE: val[0] = s->adsr.attack_ms; val[1] = s->adsr.decay_ms; val[2] = s->adsr.sustain; val[3] = s->adsr.release_ms; break;
    case ORCH_UI_PERFORMANCE: val[0] = s->section_expression; val[1] = s->excitation; val[2] = s->phrase_depth; val[3] = s->base_dynamics; break;
    case ORCH_UI_SEQUENCE:
        str_cpy(v[0], PC[s->root_pc % 12u], 12); if (s->minor) ui_cat(v[0], 12, "m");
        str_cpy(v[1], MV[s->step_transform & 3u], 12); val[2] = s->step_velocity; val[3] = s->step_gate; break;
    case ORCH_UI_ARP: val[0] = s->arp_mode; val[1] = s->arp_step_ticks; val[2] = s->arp_octaves; val[3] = s->arp_gate; break;
    case ORCH_UI_SPACE:
        if (s->room_focus) for (i = 0; i < 4u; i++) val[i] = s->room_send[i];
        else { val[0] = s->room; val[1] = s->decay; val[2] = s->damping; val[3] = s->wet; }
        break;
    case ORCH_UI_PERCUSSION: val[0] = s->percussion_preset + 1; val[1] = s->percussion_subdivisions; val[2] = s->percussion_gate; val[3] = s->percussion_swing; break;
    default: break;
    }
    for (i = 0; i < 4u; i++) {
        const char *name = s->page == ORCH_UI_SPACE && s->room_focus ? SEND[i] : L[pg][i];
        int hot = ui_hot == i && fm1_ms - ui_hot_ms < 1000u;
        if (!v[i][0])
            fmt_int(v[i], val[i]);
        cv_begin(60u, 2u * AF_S.h + 6u, T_BG);
        cv_rect(6, 2, 48, 1, T_LINE);
        cv_text(30 - text_w(&AF_S, name) / 2, 5, &AF_S, name, T_MID);
        cv_text(30 - text_w(&AF_S, v[i]) / 2, 5 + AF_S.h, &AF_S, v[i], hot ? T_ACCENT : T_TEXT);
        cv_blit(i * 60u, 152u);
    }
}

static void orch_ui_draw(void)
{
    orch_ui_snapshot_t s;
    orch_ui_display_t d;
    uint32_t f;
    int ok;
    f = irq_save();
    o_ui.page = orch_ui_page_of(sys.page);
    (void)orch_ui_service_pending_presets(&o_ui);   /* (an instrument waiting for its part to fall silent) */
    ok = orch_ui_read(&o_ui, &s);
    irq_restore(f);
    if (!ok)
        return;
    d.context = 0;
    d.fill_rect = orch_ui_fill_cb;
    d.line = orch_ui_line_cb;
    d.text = orch_ui_text_cb;
    cv_begin(240u, PLOT_H, T_BG);
    orch_ui_render(&s, &d);
    cv_blit(0, PLOT_Y);
    orch_ui_knobs(&s);
    lcd_sync();
    ui_status(sys.k_on ? (sys.arp_on ? "SEQ + ARP  PLAYING" : "SEQ PLAYING") :
              sys.arp_on ? "ARP ON  -  HOLD KEYS" :
              s.page == ORCH_UI_SEQUENCE ? "HOLD A CHORD: THE ORCHESTRA PLAYS" :
              "PRESET: INSTRUMENT  SELECT: PART");
}
#endif
