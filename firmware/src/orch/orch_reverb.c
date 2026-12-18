/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_reverb.h"
#include <stddef.h>

static const uint16_t s_comb_base[ORCH_REVERB_COMBS] = {
    1116u, 1188u, 1277u, 1356u
};
static const uint16_t s_allpass_base[ORCH_REVERB_ALLPASSES] = {
    556u, 441u
};

static void zero_bytes(void *memory, size_t count)
{
    unsigned char *p = (unsigned char *)memory;
    while (count--) *p++ = 0u;
}

static int32_t clamp32(int32_t x, int32_t lo, int32_t hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static int16_t reverb_sat16(int32_t x)
{
    return (int16_t)clamp32(x, -32768, 32767);
}

static int32_t q15(int32_t a, int32_t b)
{
    return (a * b) >> 15;
}

void orch_reverb_config_init(orch_reverb_config_t *c)
{
    uint8_t i;
    if (!c) return;
    c->room = 72u;
    c->decay = 76u;
    c->damping = 48u;
    c->wet = 30u;
    for (i = 0u; i < ORCH_REVERB_SECTIONS; ++i)
        c->send[i] = 38u;
}

void orch_reverb_clear(orch_reverb_t *r)
{
    uint8_t ch, i;
    if (!r) return;
    zero_bytes(r->comb, sizeof(r->comb));
    zero_bytes(r->allpass, sizeof(r->allpass));
    zero_bytes(r->comb_damp, sizeof(r->comb_damp));
    for (ch = 0u; ch < 2u; ++ch) {
        for (i = 0u; i < ORCH_REVERB_COMBS; ++i)
            r->comb_pos[ch][i] = 0u;
        for (i = 0u; i < ORCH_REVERB_ALLPASSES; ++i)
            r->allpass_pos[ch][i] = 0u;
    }
}

void orch_reverb_set_config(orch_reverb_t *r, const orch_reverb_config_t *c)
{
    uint8_t ch, i;
    uint16_t scale;
    if (!r || !c) return;
    r->room = c->room > 127u ? 127u : c->room;
    r->decay = c->decay > 127u ? 127u : c->decay;
    r->damping = c->damping > 127u ? 127u : c->damping;
    r->wet = c->wet > 127u ? 127u : c->wet;
    /* Coefficients are control-rate values: never divide in the audio loop. */
    r->feedback_q15 = (uint16_t)(18022u + ((uint32_t)r->decay * 13400u) / 127u);
    r->damp_keep_q15 = (uint16_t)(32767u - ((uint32_t)r->damping * 24576u) / 127u);
    for (i = 0u; i < ORCH_REVERB_SECTIONS; ++i)
        r->send[i] = c->send[i] > 127u ? 127u : c->send[i];

    /* 0.75..1.0 of each fixed line: bounded room-size control. */
    scale = (uint16_t)(24576u + ((uint32_t)r->room * 8192u) / 127u);
    for (ch = 0u; ch < 2u; ++ch) {
        for (i = 0u; i < ORCH_REVERB_COMBS; ++i) {
            uint16_t base = (uint16_t)(s_comb_base[i] + (ch ? 23u : 0u));
            uint16_t len = (uint16_t)(((uint32_t)base * scale) >> 15);
            r->comb_len[ch][i] = len ? len : 1u;
            if (r->comb_pos[ch][i] >= r->comb_len[ch][i])
                r->comb_pos[ch][i] = 0u;
        }
        for (i = 0u; i < ORCH_REVERB_ALLPASSES; ++i) {
            uint16_t base = (uint16_t)(s_allpass_base[i] + (ch ? 13u : 0u));
            uint16_t len = (uint16_t)(((uint32_t)base * scale) >> 15);
            r->allpass_len[ch][i] = len ? len : 1u;
            if (r->allpass_pos[ch][i] >= r->allpass_len[ch][i])
                r->allpass_pos[ch][i] = 0u;
        }
    }
}

void orch_reverb_get_config(const orch_reverb_t *r, orch_reverb_config_t *c)
{
    uint8_t i;
    if (!r || !c) return;
    c->room = r->room;
    c->decay = r->decay;
    c->damping = r->damping;
    c->wet = r->wet;
    for (i = 0u; i < ORCH_REVERB_SECTIONS; ++i) c->send[i] = r->send[i];
}

void orch_reverb_set_parameter(orch_reverb_t *r,
                               orch_reverb_param_t p, uint8_t value)
{
    orch_reverb_config_t c;
    if (!r) return;
    if (value > 127u) value = 127u;
    orch_reverb_get_config(r, &c);
    switch (p) {
    case ORCH_REVERB_PARAM_ROOM: c.room = value; break;
    case ORCH_REVERB_PARAM_DECAY: c.decay = value; break;
    case ORCH_REVERB_PARAM_DAMPING: c.damping = value; break;
    case ORCH_REVERB_PARAM_WET: c.wet = value; break;
    case ORCH_REVERB_PARAM_SEND_BASS: c.send[0] = value; break;
    case ORCH_REVERB_PARAM_SEND_CELLO: c.send[1] = value; break;
    case ORCH_REVERB_PARAM_SEND_VIOLA: c.send[2] = value; break;
    case ORCH_REVERB_PARAM_SEND_VIOLIN: c.send[3] = value; break;
    default: return;
    }
    orch_reverb_set_config(r, &c);
}

uint8_t orch_reverb_get_parameter(const orch_reverb_t *r,
                                  orch_reverb_param_t p)
{
    if (!r) return 0u;
    switch (p) {
    case ORCH_REVERB_PARAM_ROOM: return r->room;
    case ORCH_REVERB_PARAM_DECAY: return r->decay;
    case ORCH_REVERB_PARAM_DAMPING: return r->damping;
    case ORCH_REVERB_PARAM_WET: return r->wet;
    case ORCH_REVERB_PARAM_SEND_BASS: return r->send[0];
    case ORCH_REVERB_PARAM_SEND_CELLO: return r->send[1];
    case ORCH_REVERB_PARAM_SEND_VIOLA: return r->send[2];
    case ORCH_REVERB_PARAM_SEND_VIOLIN: return r->send[3];
    default: return 0u;
    }
}

void orch_reverb_init(orch_reverb_t *r, const orch_reverb_config_t *c)
{
    orch_reverb_config_t defaults;
    if (!r) return;
    zero_bytes(r, sizeof(*r));
    if (!c) {
        orch_reverb_config_init(&defaults);
        c = &defaults;
    }
    orch_reverb_set_config(r, c);
}

static int32_t process_channel(orch_reverb_t *r, uint8_t ch, int32_t input)
{
    int32_t sum = 0;
    uint8_t i;
    int32_t feedback = r->feedback_q15;
    int32_t damp_keep = r->damp_keep_q15;
    for (i = 0u; i < ORCH_REVERB_COMBS; ++i) {
        uint16_t pos = r->comb_pos[ch][i];
        uint16_t len = r->comb_len[ch][i];
        int32_t delayed = r->comb[ch][i][pos];
        int32_t filtered = r->comb_damp[ch][i] +
                           q15(delayed - r->comb_damp[ch][i], damp_keep);
        int32_t write = input + q15(filtered, feedback);
        r->comb_damp[ch][i] = filtered;
        r->comb[ch][i][pos] = reverb_sat16(write);
        r->comb_pos[ch][i] = (uint16_t)(pos + 1u == len ? 0u : pos + 1u);
        sum += delayed;
    }
    sum >>= 2;
    /* Two low-cost Schroeder allpass stages; coefficient 0.5. */
    for (i = 0u; i < ORCH_REVERB_ALLPASSES; ++i) {
        uint16_t pos = r->allpass_pos[ch][i];
        uint16_t len = r->allpass_len[ch][i];
        int32_t delayed = r->allpass[ch][i][pos];
        int32_t y = delayed - (sum >> 1);
        r->allpass[ch][i][pos] = reverb_sat16(sum + (delayed >> 1));
        r->allpass_pos[ch][i] = (uint16_t)(pos + 1u == len ? 0u : pos + 1u);
        sum = y;
    }
    return sum;
}

void orch_reverb_process_frame(orch_reverb_t *r,
                              const int16_t section_l[ORCH_REVERB_SECTIONS],
                              const int16_t section_r[ORCH_REVERB_SECTIONS],
                              int16_t *out_l, int16_t *out_r)
{
    int32_t in_l = 0, in_r = 0;
    int32_t wet_l, wet_r;
    uint8_t i;
    if (!r || !section_l || !section_r || !out_l || !out_r) return;
    for (i = 0u; i < ORCH_REVERB_SECTIONS; ++i) {
        in_l += q15(section_l[i], (int32_t)r->send[i] * 258);
        in_r += q15(section_r[i], (int32_t)r->send[i] * 258);
    }
    in_l = clamp32(in_l, -32768, 32767);
    in_r = clamp32(in_r, -32768, 32767);
    wet_l = process_channel(r, 0u, in_l);
    wet_r = process_channel(r, 1u, in_r);
    /* Small stereo cross-feed widens the room without another delay network. */
    {
        int32_t old_l = wet_l;
        int32_t old_r = wet_r;
        wet_l = (old_l * 7 + old_r) >> 3;
        wet_r = (old_r * 7 + old_l) >> 3;
    }
    *out_l = reverb_sat16(q15(wet_l, (int32_t)r->wet * 258));
    *out_r = reverb_sat16(q15(wet_r, (int32_t)r->wet * 258));
}
