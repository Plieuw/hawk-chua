/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_REVERB_H
#define ORCH_REVERB_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ORCH_REVERB_SECTIONS 4u
#define ORCH_REVERB_COMBS 4u
#define ORCH_REVERB_ALLPASSES 2u
#define ORCH_REVERB_MAX_COMB 1379u
#define ORCH_REVERB_MAX_ALLPASS 569u
#define ORCH_REVERB_BUDGET_BYTES (64u * 1024u)

typedef struct {
    int16_t comb[2][ORCH_REVERB_COMBS][ORCH_REVERB_MAX_COMB];
    int16_t allpass[2][ORCH_REVERB_ALLPASSES][ORCH_REVERB_MAX_ALLPASS];
    uint16_t comb_len[2][ORCH_REVERB_COMBS];
    uint16_t comb_pos[2][ORCH_REVERB_COMBS];
    uint16_t allpass_len[2][ORCH_REVERB_ALLPASSES];
    uint16_t allpass_pos[2][ORCH_REVERB_ALLPASSES];
    int32_t comb_damp[2][ORCH_REVERB_COMBS];
    uint16_t feedback_q15;
    uint16_t damp_keep_q15;
    uint8_t room;
    uint8_t decay;
    uint8_t damping;
    uint8_t wet;
    uint8_t send[ORCH_REVERB_SECTIONS];
} orch_reverb_t;

typedef struct {
    uint8_t room;       /* 0..127: effective delay lengths */
    uint8_t decay;      /* 0..127: feedback / tail */
    uint8_t damping;    /* 0..127: high-frequency absorption */
    uint8_t wet;        /* 0..127: wet return */
    uint8_t send[ORCH_REVERB_SECTIONS]; /* bass, cello, viola, violin */
} orch_reverb_config_t;

void orch_reverb_config_init(orch_reverb_config_t *config);
void orch_reverb_init(orch_reverb_t *reverb,
                      const orch_reverb_config_t *config);
void orch_reverb_set_config(orch_reverb_t *reverb,
                            const orch_reverb_config_t *config);
void orch_reverb_clear(orch_reverb_t *reverb);
void orch_reverb_get_config(const orch_reverb_t *reverb,
                            orch_reverb_config_t *config);

typedef enum {
    ORCH_REVERB_PARAM_ROOM = 0,
    ORCH_REVERB_PARAM_DECAY,
    ORCH_REVERB_PARAM_DAMPING,
    ORCH_REVERB_PARAM_WET,
    ORCH_REVERB_PARAM_SEND_BASS,
    ORCH_REVERB_PARAM_SEND_CELLO,
    ORCH_REVERB_PARAM_SEND_VIOLA,
    ORCH_REVERB_PARAM_SEND_VIOLIN
} orch_reverb_param_t;

/* UI-safe bounded control API. Values are clamped to 0..127. */
void orch_reverb_set_parameter(orch_reverb_t *reverb,
                               orch_reverb_param_t parameter, uint8_t value);
uint8_t orch_reverb_get_parameter(const orch_reverb_t *reverb,
                                  orch_reverb_param_t parameter);

/* One sample per section per call. Inputs are signed Q15 stereo section buses.
 * Call once per audio frame; no allocation, locks, or floating point. */
void orch_reverb_process_frame(orch_reverb_t *reverb,
                              const int16_t section_l[ORCH_REVERB_SECTIONS],
                              const int16_t section_r[ORCH_REVERB_SECTIONS],
                              int16_t *out_l, int16_t *out_r);

#ifdef __cplusplus
}
#endif
#endif
