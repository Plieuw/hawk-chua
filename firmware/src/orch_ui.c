/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* ORCH native 240x124 renderer. Included by ui.c in the firmware amalgamation.
 * Main-loop only: control APIs and telemetry; no DSP work or engine-struct writes. */
#include "orch_sequence.h"

/* ui.c defines this later in the same firmware translation unit. */
static int32_t ui_enc(uint32_t role);
#if FELUCCA_ORCH
static const uint16_t orch_ui_section[4] = {
    RGB(173, 82, 70), RGB(185, 128, 62), RGB(74, 151, 145), RGB(191, 157, 105)
};
static const char *const orch_ui_part_name[4] = {"BASS", "CELLO", "VIOLA", "VIOLIN"};
static uint8_t orch_ui_selected_part;
static uint8_t orch_ui_tonnetz_step;
static uint8_t orch_ui_tonnetz_lane_focus;
static uint8_t orch_ui_selected_lane;
static uint8_t orch_ui_space_send_focus;
static const orch_instrument_t orch_ui_instruments[] = {
    ORCH_VIOLIN, ORCH_VIOLA, ORCH_CELLO, ORCH_CONTRABASS,
    ORCH_PICCOLO, ORCH_FLUTE, ORCH_ALTO_FLUTE, ORCH_OBOE, ORCH_ENGLISH_HORN,
    ORCH_E_FLAT_CLARINET, ORCH_CLARINET, ORCH_BASS_CLARINET, ORCH_BASSOON, ORCH_CONTRABASSOON,
    ORCH_TRUMPET, ORCH_CORNET, ORCH_FLUGELHORN, ORCH_FRENCH_HORN, ORCH_TROMBONE,
    ORCH_BASS_TROMBONE, ORCH_EUPHONIUM, ORCH_TUBA, ORCH_HARP, ORCH_PIANO, ORCH_CELESTA,
    ORCH_ORGAN, ORCH_TIMPANI, ORCH_GLOCKENSPIEL, ORCH_XYLOPHONE, ORCH_MARIMBA,
    ORCH_VIBRAPHONE, ORCH_TUBULAR_BELLS, ORCH_TRIANGLE, ORCH_CYMBALS,
    ORCH_SNARE_DRUM, ORCH_BASS_DRUM, ORCH_TAM_TAM, ORCH_WOODBLOCK
};
static uint8_t orch_ui_instrument_index[4] = {3u, 2u, 1u, 0u};
static const char *const orch_ui_instrument_name[] = {
    "VIOLIN","VIOLA","CELLO","CONTRABASS","PICCOLO","FLUTE","ALTO FLUTE","OBOE",
    "ENGLISH HORN","E-FLAT CLAR.","CLARINET","BASS CLAR.","BASSOON","CONTRA BASSOON",
    "TRUMPET","CORNET","FLUGELHORN","FRENCH HORN","TROMBONE","BASS TROMBONE",
    "EUPHONIUM","TUBA","HARP","PIANO","CELESTA","ORGAN","TIMPANI","GLOCKENSPIEL",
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
static void orch_ui_get_range(uint8_t part,uint8_t *low,uint8_t *high)
{
    orch_sequence_config_t cfg;
    uint8_t lane;
    *low=0u; *high=127u;
    if(!orch_sequence_get_config(&cfg)) return;
    for(lane=0u;lane<ORCH_TONNETZ_LANES;lane++) {
        if(cfg.tonnetz.part[lane]==part) {
            *low=cfg.tonnetz.low[lane];
            *high=cfg.tonnetz.high[lane];
            return;
        }
    }
}
static uint8_t orch_ui_family(uint8_t part)
{
    orch_sequence_config_t cfg;
    uint8_t lane;
    if(!orch_sequence_get_config(&cfg)) return ORCH_ARP_FAMILY_STRINGS;
    for(lane=0u;lane<ORCH_TONNETZ_LANES;lane++) {
        if(cfg.tonnetz.part[lane]==part) return cfg.family[lane];
    }
    return ORCH_ARP_FAMILY_STRINGS;
}
/* Main-loop only: every page edits a bounded public control API. */
static int orch_ui_control_page(void)
{
    int32_t d;
    orch_envelope_t e;
    orch_sequence_config_t cfg;
    uint8_t low,high;
    if(sys.page==0u) {
        d=ui_enc(EN_K1);
        if(d) { orch_ui_selected_part=(uint8_t)((orch_ui_selected_part+4+(d>0?1:-1))&3u); orch_ui_hot(0u); }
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
            orch_ui_get_range(orch_ui_selected_part,&low,&high);
            if(d>0) { low=(uint8_t)(low>115u?127u:low+12u); high=(uint8_t)(high>115u?127u:high+12u); }
            else { low=(uint8_t)(low<12u?0u:low-12u); high=(uint8_t)(high<12u?0u:high-12u); }
            if(low>high) low=high;
            orch_sequence_set_part_range(orch_ui_selected_part,low,high);
            orch_ui_hot(2u);
        }
        d=ui_enc(EN_K4);
        if(d) {
            int32_t value=(int32_t)orch_get_player_expression(orch_ui_selected_part)+d*258;
            orch_set_player_expression(orch_ui_selected_part,(uint16_t)clamp(value,0,32767));
            orch_ui_hot(3u);
        }
        return 1;
    }
    if(sys.page==11u) {
        if(!orch_sequence_get_config(&cfg)) return 1;
        d=ui_enc(EN_K1);
        if(d) { orch_ui_selected_part=(uint8_t)((orch_ui_selected_part+4+(d>0?1:-1))&3u); orch_ui_hot(0u); }
        d=ui_enc(EN_K2);
        if(d) {
            int32_t pan=(int32_t)orch_get_part_pan(orch_ui_selected_part)+d*512;
            orch_set_part_pan(orch_ui_selected_part,(uint16_t)clamp(pan,0,32767));
            orch_ui_hot(1u);
        }
        orch_ui_get_range(orch_ui_selected_part,&low,&high);
        d=ui_enc(EN_K3);
        if(d) { low=(uint8_t)clamp((int32_t)low+d,0,(int32_t)high); orch_ui_hot(2u); }
        d=ui_enc(EN_K4);
        if(d) { high=(uint8_t)clamp((int32_t)high+d,(int32_t)low,127); orch_ui_hot(3u); }
        orch_sequence_set_part_range(orch_ui_selected_part,low,high);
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
        if(d) { int32_t v=(int32_t)orch_get_player_expression(orch_ui_selected_part)+d*258; orch_set_player_expression(orch_ui_selected_part,(uint16_t)clamp(v,0,32767)); orch_ui_hot(0u); }
        d=ui_enc(EN_K2);
        if(d) { int32_t v=(int32_t)orch_get_player_breath(orch_ui_selected_part)+d*258; orch_set_player_breath(orch_ui_selected_part,(uint16_t)clamp(v,0,32767)); orch_ui_hot(1u); }
        if(!orch_sequence_get_config(&cfg)) return 1;
        d=ui_enc(EN_K3); if(d) { uint8_t p=(uint8_t)clamp((int32_t)cfg.arp.probability+d*3,0,127); orch_sequence_set_arp_performance(p,cfg.arp.ornament_density,cfg.arp.staccato_gate,cfg.arp.spiccato_gate); orch_ui_hot(2u); }
        d=ui_enc(EN_K4); if(d) { uint8_t den=(uint8_t)clamp((int32_t)cfg.arp.ornament_density+d*3,0,127); orch_sequence_set_arp_performance(cfg.arp.probability,den,cfg.arp.staccato_gate,cfg.arp.spiccato_gate); orch_ui_hot(3u); }
        return 1;
    }
    if(sys.page==9u) {
        uint8_t count,step,transform,velocity,gate;
        d=ui_enc(EN_SELECT);
        if(d) { orch_ui_tonnetz_lane_focus=(uint8_t)!orch_ui_tonnetz_lane_focus; orch_ui_hot(4u); }
        if(!orch_sequence_get_config(&cfg)) return 1;
        if(orch_ui_tonnetz_lane_focus) {
            uint8_t lane=orch_ui_selected_lane,mask=cfg.tonnetz.lane_mask;
            if(lane>=ORCH_TONNETZ_LANES) lane=0u;
            d=ui_enc(EN_K1); if(d) { lane=(uint8_t)((lane+ORCH_TONNETZ_LANES+(d>0?1u:ORCH_TONNETZ_LANES-1u))%ORCH_TONNETZ_LANES); orch_ui_selected_lane=lane; orch_ui_hot(0u); }
            d=ui_enc(EN_K2);
            if(d) {
                uint8_t bit=(uint8_t)(1u<<lane);
                if(mask&bit) { if(mask!=(uint8_t)bit) mask=(uint8_t)(mask&~bit); }
                else mask=(uint8_t)(mask|bit);
                orch_sequence_set_lane_mask(mask); orch_ui_hot(1u);
            }
            low=cfg.tonnetz.low[lane]; high=cfg.tonnetz.high[lane];
            d=ui_enc(EN_K3); if(d) { low=(uint8_t)clamp((int32_t)low+d,0,(int32_t)high); orch_ui_hot(2u); }
            d=ui_enc(EN_K4); if(d) { high=(uint8_t)clamp((int32_t)high+d,(int32_t)low,127); orch_ui_hot(3u); }
            orch_sequence_set_lane_range(lane,low,high);
            return 1;
        }
        count=cfg.tonnetz.step_count?cfg.tonnetz.step_count:1u;
        if(orch_ui_tonnetz_step>=count) orch_ui_tonnetz_step=0u;
        step=orch_ui_tonnetz_step;
        transform=cfg.tonnetz.steps[step].transform;
        velocity=cfg.tonnetz.steps[step].velocity;
        gate=cfg.tonnetz.steps[step].gate;
        d=ui_enc(EN_K1); if(d) { orch_ui_tonnetz_step=(uint8_t)((step+count+(d>0?1u:count-1u))%count); step=orch_ui_tonnetz_step; transform=cfg.tonnetz.steps[step].transform; velocity=cfg.tonnetz.steps[step].velocity; gate=cfg.tonnetz.steps[step].gate; orch_ui_hot(0u); }
        d=ui_enc(EN_K2); if(d) { transform=(uint8_t)((transform+4u+(d>0?1u:3u))%4u); orch_ui_hot(1u); }
        d=ui_enc(EN_K3); if(d) { velocity=(uint8_t)clamp((int32_t)velocity+d*3,1,127); orch_ui_hot(2u); }
        d=ui_enc(EN_K4); if(d) { gate=(uint8_t)clamp((int32_t)gate+d*5,5,100); orch_ui_hot(3u); }
        (void)orch_sequence_set_step(step,transform,velocity,gate);
        return 1;
    }
    if(sys.page==6u || sys.page==18u) {
        uint8_t probability,density,staccato,spiccato;
        if(!orch_sequence_get_config(&cfg)) return 1;
        orch_sequence_set_arp_enabled(1u);
        probability=cfg.arp.probability; density=cfg.arp.ornament_density;
        staccato=cfg.arp.staccato_gate<5u?55u:cfg.arp.staccato_gate;
        spiccato=cfg.arp.spiccato_gate<5u?35u:cfg.arp.spiccato_gate;
        d=ui_enc(EN_K1); if(d) { probability=(uint8_t)clamp((int32_t)probability+d*3,0,127); orch_ui_hot(0u); }
        d=ui_enc(EN_K2); if(d) { density=(uint8_t)clamp((int32_t)density+d*3,0,127); orch_ui_hot(1u); }
        d=ui_enc(EN_K3); if(d) { staccato=(uint8_t)clamp((int32_t)staccato+d*5,5,100); orch_ui_hot(2u); }
        d=ui_enc(EN_K4); if(d) { spiccato=(uint8_t)clamp((int32_t)spiccato+d*5,5,100); orch_ui_hot(3u); }
        orch_sequence_set_arp_performance(probability,density,staccato,spiccato);
        return 1;
    }
    if(sys.page==2u) {
        static const orch_reverb_param_t room[4]={ORCH_REVERB_PARAM_ROOM,ORCH_REVERB_PARAM_DECAY,ORCH_REVERB_PARAM_DAMPING,ORCH_REVERB_PARAM_WET};
        static const orch_reverb_param_t send[4]={ORCH_REVERB_PARAM_SEND_BASS,ORCH_REVERB_PARAM_SEND_CELLO,ORCH_REVERB_PARAM_SEND_VIOLA,ORCH_REVERB_PARAM_SEND_VIOLIN};
        static const uint8_t enc[4]={EN_K1,EN_K2,EN_K3,EN_K4};
        uint8_t i;
        d=ui_enc(EN_SELECT);
        if(d) { orch_ui_space_send_focus=(uint8_t)!orch_ui_space_send_focus; orch_ui_hot(4u); }
        for(i=0u;i<4u;i++) {
            orch_reverb_param_t parameter=orch_ui_space_send_focus?send[i]:room[i];
            d=ui_enc(enc[i]);
            if(d) { int32_t value=(int32_t)orch_reverb_get_control(parameter)+d; orch_reverb_set_control(parameter,(uint8_t)clamp(value,0,127)); orch_ui_hot(i); }
        }
        return 1;
    }
    return 0;
}
static void orch_ui_footer(const char *a, const char *b, const char *c, const char *d)
{
    static const char *const L[4] = {"1", "2", "3", "4"};
    const char *const V[4] = {a,b,c,d};
    uint32_t i;
    for (i=0;i<4u;i++) {
        cv_begin(60u, KN_W + 2u * AF_S.h, T_BG);
        ui_knob(10, 0, 0, 0, 127, -1, T_THEME, 0);
        cv_text(30 - text_w(&AF_S,L[i])/2, KN_W, &AF_S, L[i], T_DIM);
        cv_text(30 - text_w(&AF_S,V[i])/2, KN_W + AF_S.h, &AF_S, V[i], T_TEXT);
        cv_blit(i * 60u, 150u);
    }
    lcd_sync();
}
static void orch_ui_plot_begin(void)
{
    uint32_t x;
    cv_begin(240u, PLOT_H, T_BG);
    /* Fine score rules: restrained, low-contrast, and cheap to draw. */
    for (x=0;x<5u;x++)
        cv_rect(8, 24 + (int32_t)x * 12, 224, 1, T_LINE);
}
static void orch_ui_home(void)
{
    orch_stats_t st;
    uint32_t i;
    char n[12], total[24];
    orch_get_stats(&st);
    orch_ui_plot_begin();
    cv_text(8, 3, &AF_S, "CONDUCTOR / ENSEMBLE", T_TEXT);
    cv_text_r(232, 3, &AF_S, "ORCH SCENE", T_THEME, T_BG);
    for (i=0;i<4u;i++) {
        int32_t y=39+(int32_t)i*22;
        uint32_t voices=st.part_active_voices[i];
        cv_rect(7,y-5,226,18,i==orch_ui_selected_part?T_LINE:T_SURF);
        cv_rect(7,y-5,2,18,orch_ui_section[i]);
        cv_text(14,y,&AF_S,orch_ui_part_name[i],T_TEXT);
        cv_text(75,y,&AF_S,orch_ui_instrument_name[orch_ui_instrument_index[i]],T_MID);
        cv_rect(164,y-1,45,5,T_LINE);
        if(voices) cv_rect(164,y-1,(int32_t)(45u*voices/ORCH_VOICES_PER_PART),5,orch_ui_section[i]);
        fmt_int(n,(int32_t)voices);
        cv_text_r(228,y,&AF_S,n,T_TEXT,T_BG);
    }
    cv_rect(8,119,224,1,T_LINE);
    fmt_int(n,(int32_t)st.active_voices);
    str_cpy(total,"VOICES ",sizeof total); ui_cat(total,sizeof total,n);
    cv_text(8,103,&AF_S,total,T_THEME);
    fmt_int(n,(int32_t)(orch_get_player_expression(orch_ui_selected_part)*100u/32767u));
    str_cpy(total,"LEVEL ",sizeof total); ui_cat(total,sizeof total,n);
    cv_text(88,103,&AF_S,total,T_MID);
    fmt_int(n,(int32_t)st.voice_steals);
    str_cpy(total,"STEALS ",sizeof total); ui_cat(total,sizeof total,n);
    cv_text_r(232,103,&AF_S,total,T_MID,T_BG);
    cv_blit(0,PLOT_Y);
    orch_ui_footer("PART","INSTR.","REGISTER","LEVEL");
}
static void orch_ui_part(void)
{
    uint8_t low=0u, high=127u;
    int32_t x,w,pan;
    char v[12];
    orch_ui_get_range(orch_ui_selected_part,&low,&high);
    x=8+(int32_t)low*224/127;
    w=((int32_t)high-(int32_t)low)*224/127;
    pan=(int32_t)orch_get_part_pan(orch_ui_selected_part)*100/32767;
    orch_ui_plot_begin();
    cv_text(8,3,&AF_S,"PART / SEATING & REGISTER",T_TEXT);
    cv_text_r(232,3,&AF_S,orch_ui_part_name[orch_ui_selected_part],T_THEME,T_BG);
    cv_rect(20,29,200,65,T_SURF);
    cv_line(120,34,120,88,T_LINE);
    cv_line(43,57,197,57,T_LINE);
    cv_line(62,40,178,40,T_LINE);
    cv_line(62,76,178,76,T_LINE);
    cv_line(62,40,120,57,T_LINE);
    cv_line(178,40,120,57,T_LINE);
    cv_line(62,76,120,57,T_LINE);
    cv_line(178,76,120,57,T_LINE);
    cv_rect(20+(int32_t)pan*200/100-5,50,10,14,orch_ui_section[orch_ui_selected_part]);
    cv_text(8,98,&AF_S,"PLAYABLE REGISTER",T_MID);
    cv_rect(8,109,224,7,T_LINE);
    cv_rect(x,109,w>1?w:2,7,orch_ui_section[orch_ui_selected_part]);
    fmt_int(v,(int32_t)low); cv_text(8,117,&AF_S,v,T_TEXT);
    fmt_int(v,(int32_t)high); cv_text_r(232,117,&AF_S,v,T_TEXT,T_BG);
    cv_blit(0,PLOT_Y);
    orch_ui_footer("PART","SEAT","LOW","HIGH");
}
static void orch_ui_envelope(void)
{
    orch_envelope_t e;
    char v[16];
    orch_get_part_envelope(orch_ui_selected_part,&e);
    orch_ui_plot_begin();
    cv_text(8,3,&AF_S,"PLAYER RESPONSE / ADSR",T_TEXT);
    cv_line(12,104,228,104,T_LINE);
    cv_line(12,28,12,104,T_LINE);
    {
        int32_t x0=12,y0=104;
        int32_t x1=12+(int32_t)(e.attack_ms>4000u?4000u:e.attack_ms)*48/4000;
        int32_t x2=x1+(int32_t)(e.decay_ms>4000u?4000u:e.decay_ms)*48/4000;
        int32_t sy=104-(int32_t)e.sustain_q15*62/32767;
        int32_t x3=210;
        cv_line(x0,y0,x1,30,T_THEME);
        cv_line(x1,30,x2,sy,T_THEME);
        cv_line(x2,sy,x3,sy,T_THEME);
        cv_line(x3,sy,228,104,T_THEME);
        cv_rect(x1-2,28,4,4,T_ACCENT);
        cv_rect(x2-2,sy-2,4,4,T_ACCENT);
    }
    fmt_int(v,(int32_t)e.attack_ms); cv_text(10,111,&AF_S,"A",T_MID); cv_text(20,111,&AF_S,v,T_TEXT);
    fmt_int(v,(int32_t)e.decay_ms); cv_text(67,111,&AF_S,"D",T_MID); cv_text(77,111,&AF_S,v,T_TEXT);
    fmt_int(v,(int32_t)e.sustain_q15*100/32767); cv_text(124,111,&AF_S,"S",T_MID); cv_text(134,111,&AF_S,v,T_TEXT);
    fmt_int(v,(int32_t)e.release_ms); cv_text(178,111,&AF_S,"R",T_MID); cv_text(188,111,&AF_S,v,T_TEXT);
    cv_blit(0,PLOT_Y);
    orch_ui_footer("ATTACK","DECAY","SUSTAIN","RELEASE");
}
static void orch_ui_performance(void)
{
    static const char *const pressure_name[]={"BOW ENERGY","BREATH","BRASS PRESSURE","PLUCK ENERGY","STRIKE ENERGY"};
    uint8_t family=orch_ui_family(orch_ui_selected_part);
    uint8_t pressure=(uint8_t)(family<5u?family:4u);
    uint16_t expr=orch_get_player_expression(orch_ui_selected_part);
    uint16_t excite=orch_get_player_breath(orch_ui_selected_part);
    orch_ui_plot_begin();
    cv_text(8,3,&AF_S,"PERFORMANCE / CONDUCTOR",T_TEXT);
    cv_line(10,95,230,95,T_LINE);
    cv_line(10,83,45,76,T_THEME); cv_line(45,76,83,53,T_THEME);
    cv_line(83,53,128,39,T_THEME); cv_line(128,39,174,49,T_THEME);
    cv_line(174,49,230,83,T_THEME);
    cv_rect(10,105,104,5,T_LINE); cv_rect(10,105,(int32_t)(104u*expr/32767u),5,orch_ui_section[orch_ui_selected_part]);
    cv_rect(126,105,104,5,T_LINE); cv_rect(126,105,(int32_t)(104u*excite/32767u),5,orch_ui_section[orch_ui_selected_part]);
    cv_text(10,115,&AF_S,"CC11 EXPRESSION",T_MID);
    cv_text_r(230,115,&AF_S,pressure_name[pressure],T_MID,T_BG);
    cv_blit(0,PLOT_Y);
    orch_ui_footer("CC11","CC2","ORN.PROB","DENSITY");
}
static void orch_ui_tonnetz(void)
{
    orch_sequence_config_t cfg;
    uint32_t i;
    char v[8];
    static const char *const tr[] = {"H","P","L","R"};
    static const char *const lanes[] = {"BASS","TENOR","ALTO","SOPR."};
    orch_sequence_get_config(&cfg);
    orch_ui_plot_begin();
    cv_text(8,3,&AF_S,(sys.page==6u || sys.page==18u)?"TONNETZ / ARTICULATION":
            orch_ui_tonnetz_lane_focus?"TONNETZ / FOUR SCORE LANES":"TONNETZ / HARMONIC PATH",T_TEXT);
    for(i=0;i<8u;i++) {
        uint32_t step=i;
        int32_t x=9+(int32_t)i*28;
        uint8_t active=(uint8_t)(step<cfg.tonnetz.step_count);
        uint8_t t=cfg.tonnetz.steps[step].transform;
        if(step==orch_ui_tonnetz_step) cv_rect(x-2,28,24,76,T_SURF);
        cv_rect(x,35,18,5,T_LINE);
        if(active) cv_rect(x,35,(int32_t)cfg.tonnetz.steps[step].velocity*18/127,5,T_THEME);
        cv_text(x+5,45,&AF_S,tr[t<4u?t:0u],step==orch_ui_tonnetz_step?T_ACCENT:T_TEXT);
        fmt_int(v,(int32_t)cfg.tonnetz.steps[step].gate);
        cv_text(x+2,59,&AF_S,v,T_MID);
        cv_line(x+9,75,x+9,91,T_LINE);
        cv_rect(x+5,88,8,4,(cfg.tonnetz.lane_mask&(1u<<(i%4u)))?orch_ui_section[i%4u]:T_DIM);
    }
    if(sys.page==6u || sys.page==18u) {
        fmt_int(v,(int32_t)cfg.arp.probability); cv_text(8,105,&AF_S,"PROB",T_MID); cv_text(34,105,&AF_S,v,T_TEXT);
        fmt_int(v,(int32_t)cfg.arp.ornament_density); cv_text(78,105,&AF_S,"DENS",T_MID); cv_text(106,105,&AF_S,v,T_TEXT);
        fmt_int(v,(int32_t)cfg.arp.staccato_gate); cv_text(148,105,&AF_S,"STA",T_MID); cv_text(174,105,&AF_S,v,T_TEXT);
        fmt_int(v,(int32_t)cfg.arp.spiccato_gate); cv_text(198,105,&AF_S,"SPI",T_MID); cv_text(222,105,&AF_S,v,T_TEXT);
        cv_blit(0,PLOT_Y);
        orch_ui_footer("PROB.","DENSITY","STACC.","SPICC.");
    } else if(orch_ui_tonnetz_lane_focus) {
        for(i=0u;i<ORCH_TONNETZ_LANES;i++) {
            int32_t x=8+(int32_t)i*57;
            uint8_t low=cfg.tonnetz.low[i],high=cfg.tonnetz.high[i];
            uint8_t enabled=(uint8_t)((cfg.tonnetz.lane_mask&(1u<<i))!=0u);
            cv_rect(x-2,99,52,24,i==orch_ui_selected_lane?T_SURF:T_BG);
            cv_text(x,101,&AF_S,lanes[i],i==orch_ui_selected_lane?T_ACCENT:T_TEXT);
            fmt_int(v,(int32_t)low); cv_text(x,113,&AF_S,v,T_MID);
            cv_text(x+16,113,&AF_S,"-",T_MID);
            fmt_int(v,(int32_t)high); cv_text(x+23,113,&AF_S,v,T_MID);
            if(enabled) cv_rect(x+42,102,6,6,orch_ui_section[i]);
        }
        cv_blit(0,PLOT_Y);
        orch_ui_footer("LANE","MASK","LOW","HIGH");
    } else {
        cv_text(8,105,&AF_S,"STEP / TRANSFORM / VELOCITY / GATE",T_MID);
        cv_blit(0,PLOT_Y);
        orch_ui_footer("STEP","P/L/R/H","VELOC.","GATE");
    }
}
static void orch_ui_space(void)
{
    static const orch_reverb_param_t sends[4]={ORCH_REVERB_PARAM_SEND_BASS,ORCH_REVERB_PARAM_SEND_CELLO,ORCH_REVERB_PARAM_SEND_VIOLA,ORCH_REVERB_PARAM_SEND_VIOLIN};
    static const char *const names[4]={"BASS","CELLO","VIOLA","VIOLIN"};
    uint8_t i;
    orch_ui_plot_begin();
    cv_text(8,3,&AF_S,orch_ui_space_send_focus?"SPACE / SECTION SENDS":"SPACE / ONE SHARED STEREO ROOM",T_TEXT);
    cv_line(18,88,222,88,T_THEME);
    cv_line(18,88,32,55,T_LINE); cv_line(32,55,120,34,T_LINE);
    cv_line(120,34,208,55,T_LINE); cv_line(208,55,222,88,T_LINE);
    cv_line(45,88,55,63,T_LINE); cv_line(55,63,120,48,T_LINE);
    cv_line(120,48,185,63,T_LINE); cv_line(185,63,195,88,T_LINE);
    cv_line(120,42,120,88,T_MID);
    cv_text(8,96,&AF_S,orch_ui_space_send_focus?"SECTION SEND LEVELS":"SHARED ROOM",T_TEXT);
    for(i=0u;i<4u;i++) {
        uint8_t value=orch_reverb_get_control(sends[i]);
        int32_t x=8+(int32_t)i*57;
        cv_text(x,106,&AF_S,names[i],i==0u&&orch_ui_space_send_focus?T_ACCENT:T_MID);
        cv_rect(x,117,48,4,T_LINE);
        cv_rect(x,117,(int32_t)(48u*value/127u),4,orch_ui_section[i]);
    }
    cv_blit(0,PLOT_Y);
    if(orch_ui_space_send_focus) orch_ui_footer("BASS","CELLO","VIOLA","VIOLIN");
    else orch_ui_footer("ROOM","DECAY","DAMP","WET");
}
static void orch_ui_draw(void)
{
    if(sys.page==0u) orch_ui_home();
    else if(sys.page==11u) orch_ui_part();
    else if(sys.page==1u) orch_ui_envelope();
    else if(sys.page==8u) orch_ui_performance();
    else if(sys.page==9u || sys.page==6u || sys.page==18u) orch_ui_tonnetz();
    else if(sys.page==2u) orch_ui_space();
    else { orch_ui_home(); }
    ui_status(sys.page==0u?"ORCH  •  CONDUCTOR":
              sys.page==11u?"PART  •  STAGE":
              sys.page==1u?"ENVELOPE  •  PLAYER":
              sys.page==8u?"PERFORMANCE  •  EXPRESSION":
              sys.page==9u||sys.page==6u||sys.page==18u?"TONNETZ  •  SEQUENCE / ARP":
              "SPACE  •  SHARED ROOM");
}
#endif
