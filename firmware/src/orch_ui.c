/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* ORCH native 240x124 renderer. Included by ui.c in the firmware amalgamation.
 * Main-loop only: control APIs and telemetry; no DSP work or engine-struct writes. */
#include "orch_sequence.h"
#if FELUCCA_ORCH
static const uint16_t orch_ui_section[4] = {
    RGB(173, 82, 70), RGB(185, 128, 62), RGB(74, 151, 145), RGB(191, 157, 105)
};
static const char *const orch_ui_part_name[4] = {"BASS", "CELLO", "VIOLA", "VIOLIN"};
static uint8_t orch_ui_selected_part;
static uint8_t orch_ui_tonnetz_step;
/* ARP and SEQ are distinct hardware pages: legacy page 6 and page 9. */
int orch_ui_is_arp_focus(void) { return sys.page == 6u; }
static const orch_instrument_t orch_ui_instruments[] = {
    ORCH_VIOLIN, ORCH_VIOLA, ORCH_CELLO, ORCH_CONTRABASS,
    ORCH_PICCOLO, ORCH_FLUTE, ORCH_OBOE, ORCH_ENGLISH_HORN,
    ORCH_CLARINET, ORCH_BASS_CLARINET, ORCH_BASSOON, ORCH_CONTRABASSOON,
    ORCH_TRUMPET, ORCH_FRENCH_HORN, ORCH_TROMBONE, ORCH_BASS_TROMBONE, ORCH_TUBA,
    ORCH_HARP, ORCH_HARPSICHORD,
    ORCH_TIMPANI, ORCH_GLOCKENSPIEL, ORCH_XYLOPHONE, ORCH_MARIMBA,
    ORCH_VIBRAPHONE, ORCH_TUBULAR_BELLS, ORCH_TRIANGLE, ORCH_CYMBALS,
    ORCH_SNARE_DRUM, ORCH_BASS_DRUM, ORCH_TAM_TAM, ORCH_WOODBLOCK
};
static uint8_t orch_ui_instrument_index[4] = {3u, 2u, 1u, 0u};
static uint16_t orch_ui_expression[4] = {32767u,32767u,32767u,32767u};
static uint16_t orch_ui_excitation[4] = {32767u,32767u,32767u,32767u};
static const char *const orch_ui_instrument_name[] = {
    "VIOLIN","VIOLA","CELLO","CONTRABASS","PICCOLO","FLUTE","OBOE","ENGLISH HORN",
    "CLARINET","BASS CLAR.","BASSOON","CONTRA BASSOON","TRUMPET","FRENCH HORN",
    "TROMBONE","BASS TROMBONE","TUBA","HARP","HARPSICHORD","TIMPANI","GLOCKENSPIEL",
    "XYLOPHONE","MARIMBA","VIBRAPHONE","TUBULAR BELLS","TRIANGLE","CYMBALS",
    "SNARE DRUM","BASS DRUM","TAM-TAM","WOODBLOCK"
};
#define ORCH_UI_INSTRUMENTS (sizeof orch_ui_instruments / sizeof orch_ui_instruments[0])

static void orch_ui_hot(uint32_t cell)
{
    ui_hot=(uint8_t)cell;
    ui_hot_ms=fm1_ms;
}
/* Called from the existing main-loop encoder dispatcher only. */
void orch_ui_cycle_part(int direction)
{
    orch_ui_selected_part=(uint8_t)((orch_ui_selected_part+4+(direction>0?1:3))&3u);
}
void orch_ui_program_change(uint8_t part,uint8_t program)
{
    uint8_t index;
    if(part>=4u) return;
    index=(uint8_t)(program%ORCH_UI_INSTRUMENTS);
    orch_ui_instrument_index[part]=index;
    orch_set_instrument(part,orch_ui_instruments[index]);
}

static int orch_ui_control_page(void)
{
    int32_t d;
    orch_envelope_t e;
    if(sys.page==0u) {
        d=ui_enc(EN_K1);
        if(d) {
            orch_ui_selected_part=(uint8_t)((orch_ui_selected_part+4+(d>0?1:-1))&3u);
            orch_ui_hot(0u);
        }
        d=ui_enc(EN_K2);
        if(d) {
            uint32_t i=(uint32_t)orch_ui_instrument_index[orch_ui_selected_part];
            i=(i+ORCH_UI_INSTRUMENTS+(d>0?1u:ORCH_UI_INSTRUMENTS-1u))%ORCH_UI_INSTRUMENTS;
            orch_ui_instrument_index[orch_ui_selected_part]=(uint8_t)i;
            orch_set_instrument(orch_ui_selected_part,orch_ui_instruments[i]);
            orch_ui_hot(1u);
        }
        d=ui_enc(EN_K3);
        if(d) {
            orch_ui_expression[orch_ui_selected_part]=(uint16_t)clamp((int32_t)orch_ui_expression[orch_ui_selected_part]+d*258,0,32767);
            orch_set_player_expression(orch_ui_selected_part,orch_ui_expression[orch_ui_selected_part]);
            orch_ui_hot(2u);
        }
        d=ui_enc(EN_K4);
        if(d) {
            orch_ui_excitation[orch_ui_selected_part]=(uint16_t)clamp((int32_t)orch_ui_excitation[orch_ui_selected_part]+d*258,0,32767);
            orch_set_player_breath(orch_ui_selected_part,orch_ui_excitation[orch_ui_selected_part]);
            orch_ui_hot(3u);
        }
        return 1;
    }
    if(sys.page==11u) {
        d=ui_enc(EN_K1);
        if(d) {
            orch_ui_selected_part=(uint8_t)((orch_ui_selected_part+4+(d>0?1:-1))&3u);
            orch_ui_hot(0u);
        }
        d=ui_enc(EN_K2);
        if(d) {
            uint32_t i=(uint32_t)orch_ui_instrument_index[orch_ui_selected_part];
            i=(i+ORCH_UI_INSTRUMENTS+(d>0?1u:ORCH_UI_INSTRUMENTS-1u))%ORCH_UI_INSTRUMENTS;
            orch_ui_instrument_index[orch_ui_selected_part]=(uint8_t)i;
            orch_set_instrument(orch_ui_selected_part,orch_ui_instruments[i]);
            orch_ui_hot(1u);
        }
        d=ui_enc(EN_K3);
        if(d) {
            orch_ui_expression[orch_ui_selected_part]=(uint16_t)clamp((int32_t)orch_ui_expression[orch_ui_selected_part]+d*258,0,32767);
            orch_set_player_expression(orch_ui_selected_part,orch_ui_expression[orch_ui_selected_part]);
            orch_ui_hot(2u);
        }
        d=ui_enc(EN_K4);
        if(d) {
            orch_ui_excitation[orch_ui_selected_part]=(uint16_t)clamp((int32_t)orch_ui_excitation[orch_ui_selected_part]+d*258,0,32767);
            orch_set_player_breath(orch_ui_selected_part,orch_ui_excitation[orch_ui_selected_part]);
            orch_ui_hot(3u);
        }
        return 1;
    }
    if(sys.page==1u) {
        if(!orch_get_part_envelope(orch_ui_selected_part,&e)) return 1;
        d=ui_enc(EN_K1); if(d) { e.attack_ms=(uint16_t)clamp((int32_t)e.attack_ms+d*10,0,ORCH_ENVELOPE_MAX_MS); orch_ui_hot(0u); }
        d=ui_enc(EN_K2); if(d) { e.decay_ms=(uint16_t)clamp((int32_t)e.decay_ms+d*10,0,ORCH_ENVELOPE_MAX_MS); orch_ui_hot(1u); }
        d=ui_enc(EN_K3); if(d) { e.sustain_q15=(uint16_t)clamp((int32_t)e.sustain_q15+d*512,0,32767); orch_ui_hot(2u); }
        d=ui_enc(EN_K4); if(d) { e.release_ms=(uint16_t)clamp((int32_t)e.release_ms+d*10,0,ORCH_ENVELOPE_MAX_MS); orch_ui_hot(3u); }
        (void)orch_set_part_envelope(orch_ui_selected_part,&e);
        return 1;
    }
    if(sys.page==8u) {
        d=ui_enc(EN_K1);
        if(d) {
            orch_ui_expression[orch_ui_selected_part]=(uint16_t)clamp((int32_t)orch_ui_expression[orch_ui_selected_part]+d*258,0,32767);
            orch_set_player_expression(orch_ui_selected_part,orch_ui_expression[orch_ui_selected_part]);
            orch_ui_hot(0u);
        }
        d=ui_enc(EN_K2);
        if(d) {
            orch_ui_excitation[orch_ui_selected_part]=(uint16_t)clamp((int32_t)orch_ui_excitation[orch_ui_selected_part]+d*258,0,32767);
            orch_set_player_breath(orch_ui_selected_part,orch_ui_excitation[orch_ui_selected_part]);
            orch_ui_hot(1u);
        }
        d=ui_enc(EN_K3);
        if(d) { orch_ui_selected_part=(uint8_t)((orch_ui_selected_part+4+(d>0?1:-1))&3u); orch_ui_hot(2u); }
        return 1;
    }
    if(sys.page==2u) {
        /* Shared-room controls are not wired yet. Consume the encoders here so
         * the legacy CHUA FX controls cannot change behind the ORCH SPACE page. */
        return 1;
    }
    if(sys.page==6u || sys.page==9u) {
        orch_sequence_config_t cfg;
        if(!orch_sequence_get_config(&cfg)) return 1;
        if(sys.page==6u) {
            uint8_t direction=cfg.pattern_direction,rate=cfg.pattern_rate;
            uint8_t gate=cfg.pattern_gate,octaves=cfg.pattern_octaves;
            d=ui_enc(EN_K1); if(d) { direction=(uint8_t)((direction+5u+(d>0?1u:4u))%5u); orch_ui_hot(0u); }
            d=ui_enc(EN_K2); if(d) { rate=(uint8_t)clamp((int32_t)rate+d,1,8); orch_ui_hot(1u); }
            d=ui_enc(EN_K3); if(d) { gate=(uint8_t)clamp((int32_t)gate+d*5,5,100); orch_ui_hot(2u); }
            d=ui_enc(EN_K4); if(d) { octaves=(uint8_t)clamp((int32_t)octaves+(d>0?1:-1),1,2); orch_ui_hot(3u); }
            /* Editing ARP parameters must not start transport as a side effect. */
            orch_sequence_set_pattern(cfg.pattern_enabled,direction,rate,gate,octaves);
        } else {
            uint8_t count=cfg.tonnetz.step_count?cfg.tonnetz.step_count:1u;
            uint8_t step,transform,velocity,gate;
            if(orch_ui_tonnetz_step>=count) orch_ui_tonnetz_step=0u;
            step=orch_ui_tonnetz_step;
            transform=cfg.tonnetz.steps[step].transform;
            velocity=cfg.tonnetz.steps[step].velocity;
            gate=cfg.tonnetz.steps[step].gate;
            d=ui_enc(EN_K1);
            if(d) {
                orch_ui_tonnetz_step=(uint8_t)((step+count+(d>0?1u:count-1u))%count);
                step=orch_ui_tonnetz_step;
                transform=cfg.tonnetz.steps[step].transform;
                velocity=cfg.tonnetz.steps[step].velocity;
                gate=cfg.tonnetz.steps[step].gate;
                orch_ui_hot(0u);
            }
            d=ui_enc(EN_K2); if(d) { transform=(uint8_t)((transform+4u+(d>0?1u:3u))%4u); orch_ui_hot(1u); }
            d=ui_enc(EN_K3); if(d) { velocity=(uint8_t)clamp((int32_t)velocity+d*3,1,127); orch_ui_hot(2u); }
            d=ui_enc(EN_K4); if(d) { gate=(uint8_t)clamp((int32_t)gate+d*5,5,100); orch_ui_hot(3u); }
            (void)orch_sequence_set_step(step,transform,velocity,gate);
        }
        return 1;
    }
    return sys.page==7u?0:1;
}

static void orch_ui_input(void)
{
    uint32_t pressed=fm1_input_edges(0)|rm_btn,b;
    int32_t d;
    kb_home=(fm1_in.buttons&btn_bit(B_HOME))!=0u;
    if(sys.page!=0u&&sys.page!=1u&&sys.page!=2u&&sys.page!=6u&&sys.page!=7u&&
       sys.page!=8u&&sys.page!=9u&&sys.page!=11u) sys.page=0u;
    if(keys_prog_req_b) {
        orch_ui_program_change(1u,(uint8_t)((keys_prog_req_b-1u)&127u));
        keys_prog_req_b=0u;
    }
    if(keys_prog_req) {
        orch_ui_program_change(orch_ui_selected_part,(uint8_t)((keys_prog_req-1u)&127u));
        keys_prog_req=0u;
    }
    for(b=0;b<NB;b++) {
        if(!(pressed&btn_bit(b))) continue;
        switch(b) {
        case B_OCTDN:
        case B_OCTUP:
            sys.octave=(int8_t)clamp(sys.octave+(b==B_OCTUP?1:-1),OCT_MIN,OCT_MAX);
            break;
        case B_SAVE:
            ui_say(settings_save()==0?"SETTINGS SAVED":"SAVE FAILED");
            break;
        case B_HOME: sys.page=0u; ui_force=1u; break;
        case B_ENV: sys.page=sys.page==1u?0u:1u; ui_force=1u; break;
        case B_FX: sys.page=sys.page==2u?0u:2u; ui_force=1u; break;
        case B_ARP: sys.page=sys.page==6u?0u:6u; ui_force=1u; break;
        case B_SEQ: sys.page=sys.page==9u?0u:9u; ui_force=1u; break;
        case B_PLAY:
            if(sys.page==6u) {
                sys.arp_on=(uint8_t)!sys.arp_on;
                if(sys.arp_on) rt_auto=3u;
                ui_say(sys.arp_on?"ARP ON":"ARP OFF");
            } else {
                sys.k_on=(uint8_t)!sys.k_on;
                if(sys.k_on) rt_auto=3u;
                ui_say(sys.k_on?"SEQUENCE ON":"SEQUENCE OFF");
            }
            break;
        case B_LFO: sys.page=sys.page==8u?0u:8u; ui_force=1u; break;
        case B_EDIT: sys.page=sys.page==11u?0u:11u; ui_force=1u; break;
        case B_SCL:
            orch_ui_cycle_part(1);
            orch_ui_hot(2u);
            ui_say("NEXT ORCHESTRA PART");
            break;
        case B_GLO: sys.page=sys.page==7u?0u:7u; ui_force=1u; break;
        case B_REC: ui_say("RECORDER NOT IN ORCH"); break;
        default: break;
        }
    }
    if(sys.page==7u) {
        d=ui_enc(EN_SELECT);
        if(d) {
            int32_t clock_mode=sys.clk_int?0:sys.autoplay?2:1;
            clock_mode=clamp(clock_mode+(d>0?1:-1),0,2);
            sys.clk_int=(uint8_t)(clock_mode==0);
            if(clock_mode) sys.autoplay=(uint8_t)(clock_mode==2);
            ui_say(clock_mode==0?"CLOCK INTERNAL":clock_mode==1?"CLOCK EXTERNAL":"CLOCK EXTERNAL + AUTOPLAY");
        }
        d=ui_enc(EN_K1);
        if(d) { sys.midi_rx=(uint8_t)clamp((int32_t)sys.midi_rx+d,0,16); keys_panic_req=1; orch_ui_hot(0u); }
        d=ui_enc(EN_K2);
        if(d) { sys.midi_usb=(uint8_t)clamp((int32_t)sys.midi_usb+d,0,3); keys_panic_req=1; orch_ui_hot(1u); }
        d=ui_enc(EN_K3);
        if(d) { sys.ch_b=(uint8_t)clamp((int32_t)sys.ch_b+d,0,16); keys_panic_req=1; orch_ui_hot(2u); }
        d=ui_enc(EN_K4);
        if(d) { sys.midi_tx=(uint8_t)clamp((int32_t)sys.midi_tx+d,0,15); orch_ui_hot(3u); }
    } else {
        (void)orch_ui_control_page();
    }
}

static void orch_ui_footer(const char *a, const char *b, const char *c, const char *d,
                            int32_t va, int32_t vb, int32_t vc, int32_t vd)
{
    static const char *const L[4] = {"1", "2", "3", "4"};
    const char *const V[4] = {a,b,c,d};
    const int32_t value[4] = {va,vb,vc,vd};
    uint32_t i;
    for (i=0;i<4u;i++) {
        cv_begin(60u, KN_W + 3u * AF_S.h, T_BG);
        if (V[i] && V[i][0] != '-') {
            cv_text(30 - text_w(&AF_S,L[i])/2, KN_W, &AF_S, L[i], T_DIM);
            cv_text(30 - text_w(&AF_S,V[i])/2, KN_W + AF_S.h, &AF_S, V[i], T_TEXT);
            if(value[i]>=0) {
                /* Live values drive the encoder ring; negative means the control is not wired. */
                ui_knob(10, 0, clamp(value[i],0,127), 0, 127, -1,
                        orch_ui_section[i], 0);
            } else {
                cv_text(30 - text_w(&AF_S,"N/A")/2, KN_W + 2*AF_S.h, &AF_S, "N/A", T_DIM);
            }
        } else {
            cv_text(30 - text_w(&AF_S,L[i])/2, KN_W, &AF_S, L[i], T_DIM);
            cv_text(30 - text_w(&AF_S,"-")/2, KN_W + AF_S.h, &AF_S, "-", T_DIM);
        }
        cv_blit(i * 60u, 150u);
    }
    lcd_sync();
}
static void orch_ui_plot_begin(void)
{
    uint32_t x;
    cv_begin(240u, PLOT_H, T_BG);
    /* Concert-console frame: nested gold rails and restrained corner ornaments.
     * All decoration uses the existing LCD line/rectangle primitives. */
    cv_line(3,2,236,2,T_THEME);
    cv_line(3,2,3,121,T_LINE);
    cv_line(236,2,236,121,T_LINE);
    cv_line(3,121,236,121,T_LINE);
    cv_line(6,5,233,5,T_LINE);
    cv_line(6,18,233,18,T_THEME);
    cv_line(7,7,15,7,T_THEME); cv_line(7,7,7,15,T_THEME);
    cv_line(232,7,224,7,T_THEME); cv_line(232,7,232,15,T_THEME);
    cv_line(7,116,15,116,T_LINE); cv_line(7,116,7,108,T_LINE);
    cv_line(232,116,224,116,T_LINE); cv_line(232,116,232,108,T_LINE);
    /* Faint staff-like rules keep graphs and stage diagrams visually anchored. */
    for (x=0;x<5u;x++)
        cv_line(10, 29 + (int32_t)x * 20, 230, 29 + (int32_t)x * 20, T_LINE);
    cv_rect(10,9,2,2,T_THEME);
    cv_rect(228,9,2,2,T_THEME);
}
static void orch_ui_header(const char *title, const char *page)
{
    /* Small lyre mark and page number unify every scene without bitmap assets. */
    cv_line(10,14,10,7,T_THEME);
    cv_line(10,7,13,4,T_THEME);
    cv_line(13,4,16,7,T_THEME);
    cv_line(16,7,16,14,T_THEME);
    cv_line(10,14,16,14,T_THEME);
    cv_line(12,6,12,13,T_THEME);
    cv_line(14,6,14,13,T_THEME);
    cv_text(25,3,&AF_S,title,T_TEXT);
    cv_text_r(230,3,&AF_S,page,T_THEME,T_BG);
}
static void orch_ui_home(void)
{
    orch_stats_t st;
    uint32_t i;
    char n[12], total[24];
    orch_get_stats(&st);
    orch_ui_plot_begin();
    orch_ui_header("ORCH HOME","01");
    /* Four compact section panels, each with a live divisi meter. */
    for(i=0;i<4u;i++) {
        int32_t y=29+(int32_t)i*20;
        uint32_t voices=st.part_active_voices[i];
        uint8_t selected=(uint8_t)(i==orch_ui_selected_part);
        cv_rect(8,y,224,17,selected?T_SURF:T_BG);
        cv_rect(8,y,3,17,orch_ui_section[i]);
        if(selected) {
            cv_line(12,y,231,y,T_THEME);
            cv_line(12,y+16,231,y+16,T_LINE);
        }
        cv_text(16,y+3,&AF_S,orch_ui_part_name[i],selected?T_THEME:T_TEXT);
        cv_text(79,y+3,&AF_S,orch_ui_instrument_name[orch_ui_instrument_index[i]],T_MID);
        cv_rect(173,y+6,39,5,T_LINE);
        if(voices) cv_rect(173,y+6,(int32_t)(39u*voices/ORCH_VOICES_PER_PART),5,orch_ui_section[i]);
        fmt_int(n,(int32_t)voices);
        cv_text_r(226,y+3,&AF_S,n,T_TEXT,T_BG);
    }
    /* The lower rail reads like a compact orchestra status strip. */
    cv_line(8,111,232,111,T_THEME);
    fmt_int(n,(int32_t)st.active_voices);
    str_cpy(total,"VOICES ",sizeof total); ui_cat(total,sizeof total,n);
    cv_text(10,114,&AF_S,total,T_THEME);
    fmt_int(n,(int32_t)st.voice_steals);
    str_cpy(total,"STEALS ",sizeof total); ui_cat(total,sizeof total,n);
    cv_text_r(230,114,&AF_S,total,T_MID,T_BG);
    cv_blit(0,PLOT_Y);
    orch_ui_footer("PART","INST","EXPR","CC2", orch_ui_selected_part*42, (int32_t)orch_ui_instrument_index[orch_ui_selected_part]*127/(int32_t)ORCH_UI_INSTRUMENTS, orch_ui_expression[orch_ui_selected_part]*127/32767, orch_ui_excitation[orch_ui_selected_part]*127/32767);
}
static const char *orch_ui_family_name(orch_instrument_t instrument)
{
    if(instrument<=ORCH_CONTRABASS) return "BOWED STRINGS";
    if(instrument<=ORCH_CONTRABASSOON) return "WOODWINDS";
    if(instrument<=ORCH_TUBA) return "BRASS";
    if(instrument<=ORCH_HARPSICHORD) return "CONTINUO";
    return "ORCHESTRAL PERCUSSION";
}
static void orch_ui_part(void)
{
    uint8_t low=0u, high=127u;
    int32_t x, w;
    uint32_t i;
    char range[20], index[20], total[8], hi[8];
    orch_instrument_t instrument=orch_ui_instruments[orch_ui_instrument_index[orch_ui_selected_part]];
    orch_get_instrument_range(instrument,&low,&high);
    x=8+(int32_t)low*224/127;
    w=((int32_t)high-(int32_t)low)*224/127;
    orch_ui_plot_begin();
    orch_ui_header("PART / INSTRUMENT","02");
    /* Score card: current part, orchestral family and instrument catalogue slot. */
    cv_rect(9,23,222,25,T_SURF);
    cv_rect(9,23,3,25,orch_ui_section[orch_ui_selected_part]);
    cv_text(17,25,&AF_S,orch_ui_part_name[orch_ui_selected_part],T_THEME);
    cv_text_r(226,25,&AF_S,orch_ui_family_name(instrument),T_MID,T_BG);
    cv_text(17,36,&AF_S,orch_ui_instrument_name[orch_ui_instrument_index[orch_ui_selected_part]],T_TEXT);
    fmt_int(index,(int32_t)orch_ui_instrument_index[orch_ui_selected_part]+1);
    ui_cat(index,sizeof index," / ");
    fmt_int(total,(int32_t)ORCH_UI_INSTRUMENTS);
    ui_cat(index,sizeof index,total);
    cv_text_r(226,36,&AF_S,index,T_THEME,T_BG);

    /* Stable stage geometry keeps the four divisi parts easy to compare. */
    cv_line(28,64,212,64,T_LINE);
    cv_line(28,64,18,88,T_LINE);
    cv_line(212,64,222,88,T_LINE);
    cv_line(18,88,222,88,T_LINE);
    cv_line(54,69,186,69,T_LINE);
    cv_line(54,69,43,84,T_LINE);
    cv_line(186,69,197,84,T_LINE);
    cv_line(43,84,197,84,T_LINE);
    for(i=0;i<4u;i++) {
        int32_t bx=31+(int32_t)i*45;
        uint8_t active=(uint8_t)(i==orch_ui_selected_part);
        cv_rect(bx,72,38,14,active?orch_ui_section[i]:T_SURF);
        cv_rect(bx+3,75,3,8,orch_ui_section[i]);
        cv_text(bx+9,76,&AF_S,i==0u?"BASS":i==1u?"CELLO":i==2u?"VIOLA":"VNL",
                active?T_BG:T_TEXT);
    }
    cv_rect(112,56,16,7,T_THEME);
    cv_line(120,63,120,68,T_THEME);
    cv_text(99,91,&AF_S,"CONDUCTOR",T_MID);
    cv_text(8,101,&AF_S,"PLAYABLE REGISTER",T_THEME);
    cv_rect(8,111,224,6,T_LINE);
    cv_rect(x,111,w>1?w:2,6,orch_ui_section[orch_ui_selected_part]);
    fmt_int(range,(int32_t)low);
    ui_cat(range,sizeof range," - ");
    fmt_int(hi,(int32_t)high);
    ui_cat(range,sizeof range,hi);
    cv_text_r(230,101,&AF_S,range,T_TEXT,T_BG);
    cv_blit(0,PLOT_Y);
    orch_ui_footer("PART","INST","EXPR","CC2", orch_ui_selected_part*42,
                   (int32_t)orch_ui_instrument_index[orch_ui_selected_part]*127/(int32_t)(ORCH_UI_INSTRUMENTS-1u),
                   orch_ui_expression[orch_ui_selected_part]*127/32767, orch_ui_excitation[orch_ui_selected_part]*127/32767);
}
static void orch_ui_envelope(void)
{
    orch_envelope_t e;
    orch_instrument_t instrument=orch_ui_instruments[orch_ui_instrument_index[orch_ui_selected_part]];
    uint32_t total, a, h, d, rel;
    int32_t x0=14, x1, x2, x3, x4=226;
    int32_t y0=91, ypeak=39, ys;
    char v[16], label[28];
    (void)orch_get_part_envelope(orch_ui_selected_part,&e);
    /* Fit all five temporal stages into the plot while preserving their
       relative durations. The display is descriptive; it does not alter ADSR. */
    a=e.attack_ms; h=e.hold_ms; d=e.decay_ms; rel=e.release_ms;
    total=a+h+d+rel;
    if(!total) total=1u;
    x1=x0+(int32_t)(208u*a/total);
    x2=x1+(int32_t)(208u*h/total);
    x3=x2+(int32_t)(208u*d/total);
    if(a && x1==x0) x1++;
    if(h && x2==x1) x2++;
    if(d && x3==x2) x3++;
    if(x1>x4-6) x1=x4-6;
    if(x2>x4-4) x2=x4-4;
    if(x3>x4-2) x3=x4-2;
    ys=y0-(int32_t)e.sustain_q15*52/32767;
    orch_ui_plot_begin();
    orch_ui_header("ENVELOPE / PLAYER","03");
    cv_rect(9,22,222,12,T_SURF);
    cv_rect(9,22,3,12,orch_ui_section[orch_ui_selected_part]);
    cv_text(16,24,&AF_S,orch_ui_instrument_name[orch_ui_instrument_index[orch_ui_selected_part]],T_TEXT);
    cv_text_r(226,24,&AF_S,e.one_shot?"ONE SHOT":"SUSTAIN",T_THEME,T_BG);

    /* A-H-D-S-R contour: hold is now visible instead of being omitted. */
    cv_line(x0,y0,x4,y0,T_LINE);
    cv_line(x0,ypeak,x4,ypeak,T_LINE);
    cv_line(x0,y0,x1,ypeak,T_THEME);
    cv_line(x1,ypeak,x2,ypeak,T_THEME);
    cv_line(x2,ypeak,x3,ys,T_THEME);
    cv_line(x3,ys,x4-12,ys,T_THEME);
    cv_line(x4-12,ys,x4,y0,T_THEME);
    cv_line(x1,ypeak,x1,y0,T_LINE);
    cv_line(x2,ypeak,x2,y0,T_LINE);
    cv_line(x3,ys,x3,y0,T_LINE);
    cv_rect(x1-2,ypeak-2,4,4,T_ACCENT);
    cv_rect(x2-2,ypeak-2,4,4,T_ACCENT);
    cv_rect(x3-2,ys-2,4,4,T_ACCENT);
    cv_text(14,96,&AF_S,"0",T_MID);
    cv_text_r(226,96,&AF_S,"TIME",T_MID,T_BG);

    fmt_int(v,(int32_t)e.attack_ms); cv_text(8,111,&AF_S,"A",T_MID); cv_text(18,111,&AF_S,v,T_TEXT);
    fmt_int(v,(int32_t)e.decay_ms); cv_text(63,111,&AF_S,"D",T_MID); cv_text(73,111,&AF_S,v,T_TEXT);
    fmt_int(v,(int32_t)e.sustain_q15*100/32767); cv_text(119,111,&AF_S,"S",T_MID); cv_text(129,111,&AF_S,v,T_TEXT);
    fmt_int(v,(int32_t)e.release_ms); cv_text(174,111,&AF_S,"R",T_MID); cv_text(184,111,&AF_S,v,T_TEXT);
    cv_blit(0,PLOT_Y);
    orch_ui_footer("ATTACK","DECAY","SUSTAIN","RELEASE",
        e.attack_ms*127/ORCH_ENVELOPE_MAX_MS,
        e.decay_ms*127/ORCH_ENVELOPE_MAX_MS,
        e.sustain_q15*127/32767,
        e.release_ms*127/ORCH_ENVELOPE_MAX_MS);
}
static void orch_ui_performance(void)
{
    orch_ui_plot_begin();
    {
        int32_t expression=(int32_t)orch_ui_expression[orch_ui_selected_part]*100/32767;
        int32_t excitation=(int32_t)orch_ui_excitation[orch_ui_selected_part]*100/32767;
        int32_t peak=30+(100-excitation)*35/100;
        int32_t tail=34+(100-expression)*42/100;
        orch_ui_header("PERFORMANCE","04");
        cv_line(10,95,230,95,T_LINE);
        /* Expression shapes the phrase's carried level; excitation its attack. */
        cv_line(10,88,45,peak+18,T_THEME);
        cv_line(45,peak+18,83,peak,T_THEME);
        cv_line(83,peak,128,peak-5,T_THEME);
        cv_line(128,peak-5,174,peak+4,T_THEME);
        cv_line(174,peak+4,230,tail,T_THEME);
        cv_rect(10,105,104,5,T_LINE);
        cv_rect(10,105,(int32_t)(104u*orch_ui_expression[orch_ui_selected_part]/32767u),5,orch_ui_section[3]);
        cv_rect(126,105,104,5,T_LINE);
        cv_rect(126,105,(int32_t)(104u*orch_ui_excitation[orch_ui_selected_part]/32767u),5,orch_ui_section[2]);
        cv_text(10,115,&AF_S,"CC11 EXPRESSION",T_MID);
        cv_text_r(230,115,&AF_S,"CC2 EXCITATION",T_MID,T_BG);
    }
    cv_blit(0,PLOT_Y);
    orch_ui_footer("CC11","CC2","PART","-", orch_ui_expression[orch_ui_selected_part]*127/32767, orch_ui_excitation[orch_ui_selected_part]*127/32767, orch_ui_selected_part*42, -1);
}
static void orch_ui_tonnetz(void)
{
    orch_sequence_config_t cfg;
    static const int16_t nx[9] = {24,52,80,108,136,164,192,216,120};
    static const int16_t ny[9] = {48,32,48,32,48,32,48,32,72};
    static const char *const tr[] = {"H","P","L","R"};
    static const char *const lane[] = {"B","T","A","S"};
    uint32_t i;
    char v[8];
    (void)orch_sequence_get_config(&cfg);
    orch_ui_plot_begin();
    if(sys.page==9u) {
        orch_ui_header("TONNETZ / SEQ","05");
        /* Tonnetz as a connected harmonic map. Each selected step is
         * numbered in sequence order; colour marks the active path. */
        for(i=0;i<4u;i++) {
            int32_t lx=24+(int32_t)i*28;
            cv_line(lx,48,lx+28,32,T_LINE);
            cv_line(lx,48,lx+28,64,T_LINE);
            cv_line(lx+28,32,lx+56,48,T_LINE);
            cv_line(lx+28,64,lx+56,48,T_LINE);
        }
        cv_line(52,32,52,64,T_LINE);
        cv_line(108,32,108,64,T_LINE);
        cv_line(164,32,164,64,T_LINE);
        for(i=0;i<8u;i++) {
            uint8_t active=(uint8_t)(i<cfg.tonnetz.step_count);
            uint8_t t=cfg.tonnetz.steps[i].transform;
            int32_t x=nx[i], y=ny[i];
            if(i && active && i<cfg.tonnetz.step_count)
                cv_line(nx[i-1u],ny[i-1u],x,y,
                        (i==orch_ui_tonnetz_step || i-1u==orch_ui_tonnetz_step)?T_ACCENT:T_THEME);
            if(i==orch_ui_tonnetz_step) {
                cv_rect(x-9,y-9,18,18,T_SURF);
                cv_rect(x-7,y-7,14,14,T_ACCENT);
            } else cv_rect(x-4,y-4,8,8,active?T_THEME:T_DIM);
            cv_text(x-2,y+7,&AF_S,tr[t<4u?t:0u],
                    i==orch_ui_tonnetz_step?T_BG:active?T_TEXT:T_DIM);
            if(active) {
                char step_no[4];
                fmt_int(step_no,(int32_t)i+1);
                cv_text(x-2,y-13,&AF_S,step_no,T_MID);
            }
        }
        cv_text(8,82,&AF_S,"H HOLD  P PAR  L LEAD  R REL",T_MID);
        /* Four persistent orchestral lanes; muted lanes remain visible. */
        for(i=0;i<4u;i++) {
            int32_t y=94+(int32_t)i*6;
            uint8_t enabled=(uint8_t)(cfg.tonnetz.lane_mask&(1u<<i));
            cv_rect(9,y,5,5,enabled?orch_ui_section[i]:T_DIM);
            cv_text(18,y-1,&AF_S,lane[i],enabled?T_TEXT:T_DIM);
            cv_line(34,y+2,230,y+2,T_LINE);
            if(enabled) {
                uint32_t step;
                for(step=0;step<8u;step++)
                    if(step<cfg.tonnetz.step_count)
                        cv_rect(39+(int32_t)step*23,y,7,4,orch_ui_section[i]);
            }
        }
        cv_blit(0,PLOT_Y);
        orch_ui_footer("STEP","P/L/R/H","VELOC.","GATE", orch_ui_tonnetz_step*127/((cfg.tonnetz.step_count>1u)?cfg.tonnetz.step_count-1u:1u), cfg.tonnetz.steps[orch_ui_tonnetz_step].transform*42, cfg.tonnetz.steps[orch_ui_tonnetz_step].velocity, cfg.tonnetz.steps[orch_ui_tonnetz_step].gate*127/100);
    } else {
        /* Eight-note score strip: note order and gate length are explicit. */
        {
            static const char *const dn[]={"UP","DOWN","UP/DN","DN/UP","ROTATE"};
            uint8_t count=0u;
            uint8_t slots=cfg.pattern_rate>8u?8u:cfg.pattern_rate;
            for(i=0u;i<4u;i++) if(cfg.tonnetz.lane_mask&(1u<<i)) count++;
            orch_ui_header("TONNETZ / ARP","06");
            cv_text_r(230,3,&AF_S,dn[cfg.pattern_direction%5u],T_ACCENT,T_BG);
            cv_text(8,20,&AF_S,cfg.pattern_enabled?"PATTERN ON":"PATTERN OFF",cfg.pattern_enabled?T_ACCENT:T_DIM);
            cv_text_r(230,20,&AF_S,cfg.arp.enabled_mask?"ORNAMENTS ON":"ORNAMENTS OFF",
                      cfg.arp.enabled_mask?T_THEME:T_DIM,T_BG);
            for(i=0;i<4u;i++) {
                int32_t y=36+(int32_t)i*17;
                uint8_t enabled=(uint8_t)(cfg.tonnetz.lane_mask&(1u<<i));
                cv_text(8,y,&AF_S,lane[i],enabled?orch_ui_section[i]:T_DIM);
                cv_line(25,y+5,230,y+5,T_LINE);
            }
            if(count) {
                uint8_t active=0u, total=(uint8_t)(count*cfg.pattern_octaves);
                for(i=0;i<slots;i++) {
                    uint8_t pos,idx;
                    int32_t x=30+(int32_t)i*24;
                    if(cfg.pattern_direction==ORCH_PATTERN_UP) pos=(uint8_t)(i%total);
                    else if(cfg.pattern_direction==ORCH_PATTERN_DOWN) pos=(uint8_t)(total-1u-(i%total));
                    else if(cfg.pattern_direction==ORCH_PATTERN_UP_DOWN) {
                        uint8_t cycle=(uint8_t)(total>1u?2u*total-2u:1u),p=(uint8_t)(i%cycle);
                        pos=p<total?p:(uint8_t)(cycle-p);
                    } else if(cfg.pattern_direction==ORCH_PATTERN_DOWN_UP) {
                        uint8_t cycle=(uint8_t)(total>1u?2u*total-2u:1u),p=(uint8_t)(i%cycle);
                        pos=p<total?(uint8_t)(total-1u-p):(uint8_t)(p-total+1u);
                    } else pos=(uint8_t)(i%total);
                    idx=(uint8_t)(pos%count);
                    /* Show the actual lane selected at each subdivision. */
                    {
                        uint8_t lane_id=0u,k=0u;
                        for(k=0u;k<4u;k++) if(cfg.tonnetz.lane_mask&(1u<<k)) {
                            if(lane_id==idx) { active=k; break; }
                            lane_id++;
                        }
                    }
                    cv_rect(x,36+(int32_t)active*17-2,11,8,orch_ui_section[active]);
                    cv_rect(x,36+(int32_t)active*17+6,11,2,T_LINE);
                }
            }
            cv_text(8,108,&AF_S,"UP  DOWN  UP/DOWN  DOWN/UP  ROTATE",T_MID);
            cv_text_r(232,120,&AF_S,cfg.pattern_octaves==2u?"2 OCT":"1 OCT",T_THEME,T_BG);
            cv_blit(0,PLOT_Y);
        }
        orch_ui_footer("DIRECTION","RATE","GATE","OCTAVES", cfg.pattern_direction*32, cfg.pattern_rate*16, cfg.pattern_gate*127/100, (cfg.pattern_octaves-1u)*127);
    }
}
static void orch_ui_space(void)
{
    uint32_t i;
    orch_ui_plot_begin();
    orch_ui_header("SPACE / CONCERT HALL","07");
    /* Architectural arch motif, drawn with straight segments for the FM1 LCD. */
    cv_line(24,103,24,65,T_LINE); cv_line(24,65,43,42,T_THEME);
    cv_line(43,42,76,29,T_THEME); cv_line(76,29,120,25,T_THEME);
    cv_line(120,25,164,29,T_THEME); cv_line(164,29,197,42,T_THEME);
    cv_line(197,42,216,65,T_THEME); cv_line(216,65,216,103,T_LINE);
    cv_line(43,103,43,69,T_LINE); cv_line(43,69,60,51,T_LINE);
    cv_line(60,51,88,41,T_LINE); cv_line(88,41,120,38,T_LINE);
    cv_line(120,38,152,41,T_LINE); cv_line(152,41,180,51,T_LINE);
    cv_line(180,51,197,69,T_LINE); cv_line(197,69,197,103,T_LINE);
    cv_line(8,103,232,103,T_THEME);
    for(i=0;i<7u;i++) {
        int32_t x=18+(int32_t)i*34;
        cv_line(x,103,x,91,T_LINE);
        cv_rect(x-2,88,4,3,T_MID);
    }
    cv_text(10,109,&AF_S,"SHARED STEREO REVERB",T_TEXT);
    cv_text_r(230,109,&AF_S,"REVERB N/A",T_ACCENT,T_BG);
    cv_blit(0,PLOT_Y);
    orch_ui_footer("ROOM","DECAY","DAMP","WET",-1,-1,-1,-1);
}
static void orch_ui_draw(void)
{
    if(sys.page==0u) orch_ui_home();
    else if(sys.page==11u) orch_ui_part();
    else if(sys.page==1u) orch_ui_envelope();
    else if(sys.page==8u) orch_ui_performance();
    else if(sys.page==6u || sys.page==9u) orch_ui_tonnetz();
    else if(sys.page==2u) orch_ui_space();
    else if(sys.page==7u) draw_midi();
    else { orch_ui_home(); }
    ui_status(sys.page==0u?"ORCH / CONDUCTOR":
              sys.page==11u?"PART / STAGE":
              sys.page==1u?"ENVELOPE / PLAYER":
              sys.page==8u?"PERFORMANCE / EXPRESSION":
              sys.page==6u?"TONNETZ / ARP":
              sys.page==9u?"TONNETZ / SEQUENCE":
              sys.page==7u?"MIDI / TRANSPORT":"SPACE / SHARED ROOM");
}
#endif
