/* SPDX-License-Identifier: GPL-3.0-only */
/* LIMINAL basis: the shared event layer (the design document, section 6: "one shared event structure, so that one
 * key can drive several subsystems at once"). Every note from the keys and from MIDI goes through ev_dispatch;
 * nothing else talks to the synth. Today the only zone is PITCH and it plays the synth (the fallback mapping, MATRIX
 * at its simplest); TIMBRE, MOTION, RHYTHM and SPACE get their handlers here when they exist.
 *
 * Note bookkeeping lives here too, once for all sources: a note held by several sources (two keys at different
 * octaves, a key and MIDI) sounds once and ends when the last one lets go, so no subsystem ever sees a doubled note
 * on or a lost note off (section 6, "no double note-on / note-off").
 *
 * Audio ISR only (keys.c's keys_block calls it once a block): no locking needed. */

enum { EV_NOTE_ON, EV_NOTE_OFF, EV_ALL_OFF };
enum { SRC_KEY, SRC_USB, SRC_TRS };
enum { ZONE_PITCH = 1u << 0, ZONE_TIMBRE = 1u << 1, ZONE_MOTION = 1u << 2, ZONE_RHYTHM = 1u << 3,
       ZONE_SPACE = 1u << 4 };

typedef struct {
    uint8_t type, src;
    uint8_t note, vel;           /* MIDI note 0..127, velocity 1..127 */
    uint8_t key;                 /* the physical key 0..NKEYS-1 (SRC_KEY), else 0xFF */
    uint8_t zones;               /* ZONE_* this event drives (the key's DNA; MIDI: PITCH) */
} lm_ev_t;

/* key DNA: per physical key, which zones it drives. All PITCH for now (the plain keyboard) */
static uint8_t key_dna[NKEYS];

static uint8_t ev_held[128];                     /* sources holding each note */

static void ev_init(void)
{
    uint32_t k;
    for (k = 0; k < NKEYS; k++)
        key_dna[k] = ZONE_PITCH;
    for (k = 0; k < 128u; k++)
        ev_held[k] = 0;
}

static void ev_dispatch(const lm_ev_t *e)
{
    sys.ev_count++;
    switch (e->type) {
    case EV_NOTE_ON:
        if (!(e->zones & ZONE_PITCH))
            return;
        if (ev_held[e->note] < 255u)
            ev_held[e->note]++;
        synth_note_on(e->note, e->vel);          /* (again while held: the synth takes its own voice over) */
        break;
    case EV_NOTE_OFF:
        if (!(e->zones & ZONE_PITCH) || !ev_held[e->note])
            return;
        if (--ev_held[e->note] == 0u)
            synth_note_off(e->note);
        break;
    case EV_ALL_OFF: {
        uint32_t k;
        for (k = 0; k < 128u; k++)
            ev_held[k] = 0;
        synth_all_off();
        break;
    }
    }
}

static void ev_note(uint32_t type, uint32_t src, uint32_t note, uint32_t vel, uint32_t key)
{
    lm_ev_t e;
    e.type = (uint8_t)type;
    e.src = (uint8_t)src;
    e.note = (uint8_t)(note & 127u);
    e.vel = (uint8_t)(vel & 127u);
    e.key = (uint8_t)key;
    e.zones = key < NKEYS ? key_dna[key] : ZONE_PITCH;
    ev_dispatch(&e);
}
