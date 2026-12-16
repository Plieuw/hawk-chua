/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "orch_engine.h"
#include "orch_sequence.h"
int main(void)
{
    orch_sequence_config_t c;
    orch_sequence_stats_t ss;
    orch_stats_t es;
    int32_t audio[512];
    uint8_t queued;
    /* Enabling the ORCH ARP page must not opt the user into ornaments.
       With default probability/density zero, only the four Tonnetz source notes are emitted. */
    orch_init();
    orch_sequence_config_init(&c);
    orch_sequence_set_lane_range(2u,52u,79u);
    orch_sequence_set_lane_range(4u,1u,2u); /* invalid lane is ignored */
    assert(orch_sequence_get_config(&c));
    assert(c.tonnetz.low[2]==52u && c.tonnetz.high[2]==79u);
    c.tonnetz.step_count=1u;
    c.tonnetz.steps[0].transform=ORCH_TONNETZ_HOLD;
    c.tonnetz.steps[0].velocity=100u;
    c.tonnetz.steps[0].gate=80u;
    orch_sequence_configure(&c);
    orch_sequence_set_arp_enabled(1u);
    queued=orch_sequence_step(0u,0u,1000u,24u);
    assert(queued==8u); /* four source attacks plus four paired note-offs */
    orch_render_q15(audio,1u);
    orch_get_stats(&es);
    assert(es.note_ons==4u && es.active_voices==4u);

    orch_init();
    orch_sequence_config_init(&c);
    c.tonnetz.step_count=1u;
    c.tonnetz.steps[0].transform=ORCH_TONNETZ_HOLD;
    c.tonnetz.steps[0].velocity=100u;
    c.tonnetz.steps[0].gate=80u;
    c.arp.enabled_mask=ORCH_ARP_MASK(ORCH_ARP_ARTIC_TRILL);
    c.arp.probability=127u;
    c.arp.ornament_density=127u;
    c.arp.segments=4u;
    c.arp.neighbor_interval=2u;
    orch_sequence_configure(&c);
    queued=orch_sequence_step(0u,0u,1000u,24u);
    assert(queued==32u);
    orch_sequence_get_stats(&ss);
    assert(ss.steps==1u && ss.generated_intents==4u);
    assert(ss.queued_events==32u && ss.rejected_events==0u);
    orch_get_stats(&es);
    assert(es.event_overflows==0u);
    orch_render_q15(audio,1u);
    orch_get_stats(&es);
    assert(es.note_ons==4u && es.active_voices==4u);
    orch_render_q15(audio,199u);
    orch_get_stats(&es);
    assert(es.note_offs==0u);
    orch_render_q15(audio,1u);
    orch_get_stats(&es);
    assert(es.note_ons==8u && es.note_offs==4u);
    puts("ORCH sequence: Tonnetz lanes -> ARP ornaments -> sorted shared event queue: ok");
    return 0;
}
