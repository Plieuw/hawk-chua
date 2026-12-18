/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_instrument_preset.h"

/* Envelopes: attack and release from the recorded instruments (tools/sample_measurements.json: the 25th percentile
 * of 10 -> 90 % attack at forte, the measured release), percussion decays from measured T60. */
static const orch_instrument_preset_t s_presets[ORCH_PRESET_COUNT] = {
    {"Violin", ORCH_FAMILY_STRINGS, ORCH_STRING_PROFILE_VIOLIN, {80u,180u,108u,140u}, 48u, 96u, 55u,96u,74u,ORCH_ROLE_UPPER_MELODY,ORCH_ARTICULATION_LEGATO,100u},
    {"Viola", ORCH_FAMILY_STRINGS, ORCH_STRING_PROFILE_VIOLA, {110u,190u,108u,120u}, 56u, 96u, 48u,84u,64u,ORCH_ROLE_INNER_HARMONY,ORCH_ARTICULATION_LEGATO,100u},
    {"Cello", ORCH_FAMILY_STRINGS, ORCH_STRING_PROFILE_CELLO, {110u,210u,112u,150u}, 68u, 96u, 36u,72u,54u,ORCH_ROLE_COUNTERLINE,ORCH_ARTICULATION_LEGATO,100u},
    {"Contrabass", ORCH_FAMILY_STRINGS, ORCH_STRING_PROFILE_CONTRABASS, {140u,240u,110u,180u}, 78u, 96u, 28u,60u,43u,ORCH_ROLE_LOW_FOUNDATION,ORCH_ARTICULATION_LEGATO,100u},
    {"Pizzicato Strings", ORCH_FAMILY_STRINGS, ORCH_STRING_PROFILE_VIOLIN, {2u,170u,0u,35u}, 58u, 96u, 36u,88u,60u,ORCH_ROLE_INNER_HARMONY,ORCH_ARTICULATION_PIZZICATO,55u},
    {"Flute", ORCH_FAMILY_WOODWINDS, ORCH_WIND_PROFILE_FLUTE, {50u,100u,112u,80u}, 42u, 100u, 60u,96u,78u,ORCH_ROLE_BREATHING_LINE,ORCH_ARTICULATION_LEGATO,100u},
    {"Piccolo", ORCH_FAMILY_WOODWINDS, ORCH_WIND_PROFILE_PICCOLO, {40u,90u,110u,70u}, 38u, 100u, 72u,108u,90u,ORCH_ROLE_UPPER_MELODY,ORCH_ARTICULATION_LEGATO,100u},
    {"Oboe", ORCH_FAMILY_WOODWINDS, ORCH_WIND_PROFILE_OBOE, {25u,130u,114u,150u}, 50u, 108u, 58u,91u,74u,ORCH_ROLE_BREATHING_LINE,ORCH_ARTICULATION_LEGATO,100u},
    {"Clarinet", ORCH_FAMILY_WOODWINDS, ORCH_WIND_PROFILE_CLARINET, {15u,120u,112u,80u}, 60u, 100u, 50u,91u,69u,ORCH_ROLE_BREATHING_LINE,ORCH_ARTICULATION_LEGATO,100u},
    {"Bassoon", ORCH_FAMILY_WOODWINDS, ORCH_WIND_PROFILE_BASSOON, {30u,160u,114u,120u}, 72u, 108u, 34u,76u,55u,ORCH_ROLE_COUNTERLINE,ORCH_ARTICULATION_LEGATO,100u},
    {"French Horn", ORCH_FAMILY_BRASS, ORCH_BRASS_PROFILE_HORN, {100u,150u,116u,120u}, 46u, 110u, 41u,82u,62u,ORCH_ROLE_BRASS_SUPPORT,ORCH_ARTICULATION_LEGATO,100u},
    {"Trumpet", ORCH_FAMILY_BRASS, ORCH_BRASS_PROFILE_TRUMPET, {40u,120u,112u,100u}, 54u, 112u, 55u,88u,72u,ORCH_ROLE_UPPER_MELODY,ORCH_ARTICULATION_MARCATO,82u},
    {"Trombone", ORCH_FAMILY_BRASS, ORCH_BRASS_PROFILE_TROMBONE, {30u,140u,116u,110u}, 66u, 112u, 40u,77u,58u,ORCH_ROLE_BRASS_SUPPORT,ORCH_ARTICULATION_LEGATO,100u},
    {"Tuba", ORCH_FAMILY_BRASS, ORCH_BRASS_PROFILE_TUBA, {25u,180u,118u,100u}, 76u, 116u, 28u,65u,45u,ORCH_ROLE_LOW_FOUNDATION,ORCH_ARTICULATION_LEGATO,100u},
    {"Timpani", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_TIMPANI, {2u,280u,0u,45u}, 62u, 96u, 36u,60u,48u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_MARCATO,45u},
    {"Concert Snare", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_SNARE, {1u,400u,0u,40u}, 58u, 96u, 38u,76u,57u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_MARCATO,35u},
    {"Bass Drum", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_BASS_DRUM, {1u,1200u,0u,80u}, 64u, 96u, 24u,52u,36u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_MARCATO,30u},
    {"Suspended Cymbal", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_CYMBAL, {1u,4500u,0u,400u}, 70u, 96u, 48u,96u,72u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_MARCATO,100u},
    {"Orchestral Triangle", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_TRIANGLE, {1u,6500u,0u,300u}, 56u, 96u, 72u,108u,84u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_MARCATO,100u},
    {"English Horn", ORCH_FAMILY_WOODWINDS, ORCH_WIND_PROFILE_OBOE, {30u,150u,110u,150u}, 54u, 104u, 52u,81u,66u,ORCH_ROLE_BREATHING_LINE,ORCH_ARTICULATION_LEGATO,100u},
    {"Bass Clarinet", ORCH_FAMILY_WOODWINDS, ORCH_WIND_PROFILE_CLARINET, {20u,150u,112u,90u}, 70u, 100u, 34u,77u,52u,ORCH_ROLE_COUNTERLINE,ORCH_ARTICULATION_LEGATO,100u},
    {"Contrabassoon", ORCH_FAMILY_WOODWINDS, ORCH_WIND_PROFILE_BASSOON, {40u,180u,114u,140u}, 76u, 110u, 22u,53u,38u,ORCH_ROLE_LOW_FOUNDATION,ORCH_ARTICULATION_LEGATO,100u},
    {"Bass Trombone", ORCH_FAMILY_BRASS, ORCH_BRASS_PROFILE_TROMBONE, {35u,150u,116u,120u}, 72u, 114u, 34u,67u,48u,ORCH_ROLE_LOW_FOUNDATION,ORCH_ARTICULATION_LEGATO,100u},
    {"Harp", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_HARP, {2u,2400u,0u,300u}, 40u, 96u, 24u,103u,60u,ORCH_ROLE_INNER_HARMONY,ORCH_ARTICULATION_LEGATO,100u},
    {"Harpsichord", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_HARPSICHORD, {1u,1500u,0u,120u}, 60u, 96u, 29u,89u,60u,ORCH_ROLE_INNER_HARMONY,ORCH_ARTICULATION_LEGATO,100u},
    {"Tam-tam", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_TAMTAM, {6u,12000u,0u,800u}, 72u, 96u, 24u,72u,40u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_MARCATO,100u},
    {"Tambourine", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_TAMBOURINE, {1u,600u,0u,60u}, 52u, 96u, 48u,96u,72u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_MARCATO,40u},
    {"Woodblock", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_WOODBLOCK, {1u,120u,0u,20u}, 60u, 96u, 60u,96u,76u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_STACCATO,30u},
    {"Glockenspiel", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_GLOCKENSPIEL, {1u,2200u,0u,300u}, 50u, 96u, 79u,108u,91u,ORCH_ROLE_UPPER_MELODY,ORCH_ARTICULATION_LEGATO,100u},
    {"Xylophone", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_XYLOPHONE, {1u,600u,0u,80u}, 66u, 96u, 65u,108u,84u,ORCH_ROLE_UPPER_MELODY,ORCH_ARTICULATION_STACCATO,60u},
    {"Marimba", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_MARIMBA, {2u,1300u,0u,200u}, 58u, 96u, 45u,96u,66u,ORCH_ROLE_INNER_HARMONY,ORCH_ARTICULATION_LEGATO,100u},
    {"Vibraphone", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_VIBRAPHONE, {2u,3600u,0u,500u}, 46u, 96u, 53u,89u,70u,ORCH_ROLE_INNER_HARMONY,ORCH_ARTICULATION_LEGATO,100u},
    {"Tubular Bells", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_TUBULAR_BELLS, {2u,5000u,0u,800u}, 68u, 96u, 60u,77u,67u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_MARCATO,100u},
    {"Orchestral Kit", ORCH_FAMILY_PERCUSSION, ORCH_PERCUSSION_PROFILE_TIMPANI, {1u,6000u,0u,200u}, 64u, 96u, 35u,86u,48u,ORCH_ROLE_PERCUSSIVE_ACCENT,ORCH_ARTICULATION_MARCATO,100u}
};

static const char *const s_short_names[ORCH_PRESET_COUNT] = {
    "VIOLIN","VIOLA","CELLO","C.BASS","PIZZ","FLUTE","PICCOLO","OBOE",
    "CLARINET","BASSOON","HORN","TRUMPET","TROMBONE","TUBA","TIMPANI",
    "SNARE","BASSDRUM","CYMBAL","TRIANGLE","E.HORN","B.CLAR","C.BSN",
    "B.TROMB","HARP","HARPSCHD","TAMTAM","TAMBRN","WOODBLK","GLOCK",
    "XYLO","MARIMBA","VIBES","BELLS","KIT"
};

const char *orch_preset_short_name(orch_preset_id_t id)
{
    if ((unsigned)id >= (unsigned)ORCH_PRESET_COUNT) return "?";
    return s_short_names[id];
}

orch_preset_id_t orch_drum_map_find(uint8_t note)
{
    switch (note) {
    case 35u: case 36u: return ORCH_PRESET_BASS_DRUM;
    case 37u: case 38u: case 40u: return ORCH_PRESET_CONCERT_SNARE;
    case 41u: case 43u: case 45u: case 47u: case 48u: case 50u:
        return ORCH_PRESET_TIMPANI;
    case 49u: case 51u: case 57u: case 59u: return ORCH_PRESET_SUSPENDED_CYMBAL;
    case 52u: case 55u: return ORCH_PRESET_TAMTAM;
    case 54u: return ORCH_PRESET_TAMBOURINE;
    case 76u: case 77u: return ORCH_PRESET_WOODBLOCK;
    case 80u: case 81u: return ORCH_PRESET_ORCHESTRAL_TRIANGLE;
    case 82u: return ORCH_PRESET_GLOCKENSPIEL;
    case 83u: return ORCH_PRESET_XYLOPHONE;
    case 84u: return ORCH_PRESET_MARIMBA;
    case 85u: return ORCH_PRESET_VIBRAPHONE;
    case 86u: return ORCH_PRESET_TUBULAR_BELLS;
    default: return ORCH_PRESET_COUNT;
    }
}


static uint32_t scale_duration_percent(uint32_t duration, uint32_t percent);

/* Four-cell performance tables are deliberately compact and immutable.
 * They alter phrasing/energy, never the Tonnetz pitches or step positions.
 * Order/lift are exposed to the ARP adapter; velocity/gate are applied by
 * orch_preset_shape_phrase_event(). */
static const orch_instrument_phrase_profile_t s_phrase_profiles[ORCH_PRESET_COUNT] = {
 /* seq vel, arp vel, seq gate, arp gate, accents[4], order[4], lift[4] */
 {104,100,96,88,{0,8,3,6},{0,1,2,1},{0,0,1,0}}, /* violin */
 {100,96,94,86,{0,5,2,4},{0,2,1,2},{0,0,0,0}}, /* viola */
 {98,94,92,84,{0,7,2,5},{0,1,2,1},{0,0,1,0}}, /* cello */
 {96,92,90,82,{0,6,2,4},{0,2,1,2},{0,0,0,0}}, /* contrabass */
 {112,108,52,48,{12,0,8,0},{0,2,1,2},{0,0,0,0}}, /* pizzicato */
 {98,102,94,90,{0,4,2,6},{0,2,1,2},{0,0,0,1}}, /* flute */
 {102,106,92,88,{0,5,2,8},{0,1,2,1},{0,0,0,1}}, /* piccolo */
 {106,100,96,90,{0,7,3,5},{0,2,1,2},{0,0,0,0}}, /* oboe */
 {96,98,94,88,{0,3,2,5},{0,1,2,1},{0,0,0,1}}, /* clarinet */
 {98,94,92,86,{0,6,2,4},{0,2,1,2},{0,0,0,0}}, /* bassoon */
 {106,100,96,90,{0,8,3,6},{0,0,2,1},{0,1,0,0}}, /* horn */
 {116,108,82,76,{16,4,10,2},{0,0,2,1},{0,1,0,0}}, /* trumpet */
 {108,100,90,84,{0,10,4,7},{0,2,0,1},{0,0,0,0}}, /* trombone */
 {104,96,92,86,{0,8,3,5},{0,0,2,1},{0,0,0,0}}, /* tuba */
 {112,104,45,42,{18,2,10,2},{0,2,1,2},{0,0,0,0}}, /* timpani */
 {118,108,35,32,{20,0,12,0},{0,0,2,1},{0,0,0,0}}, /* concert snare */
 {120,112,30,28,{24,0,8,0},{0,0,0,0},{0,0,0,0}}, /* bass drum */
 {104,100,100,96,{0,4,8,12},{0,1,2,3},{0,0,0,0}}, /* suspended cymbal */
 {108,104,100,96,{0,2,5,9},{0,1,2,3},{0,0,0,0}}, /* triangle */
 {102,98,96,88,{0,6,2,5},{0,2,1,2},{0,0,0,0}}, /* english horn */
 {98,94,94,86,{0,5,2,4},{0,1,2,1},{0,0,0,0}}, /* bass clarinet */
 {96,92,92,84,{0,6,2,4},{0,2,1,2},{0,0,0,0}}, /* contrabassoon */
 {108,100,90,84,{0,10,4,7},{0,2,0,1},{0,0,0,0}}, /* bass trombone */
 {100,104,100,96,{0,4,2,6},{0,1,2,3},{0,0,1,1}}, /* harp */
 {104,108,100,96,{6,0,4,0},{0,1,2,3},{0,0,0,1}}, /* harpsichord */
 {110,100,100,96,{16,0,4,0},{0,0,0,0},{0,0,0,0}}, /* tam-tam */
 {108,104,40,36,{12,0,8,4},{0,1,2,3},{0,0,0,0}}, /* tambourine */
 {112,108,30,28,{14,0,8,0},{0,2,1,2},{0,0,0,0}}, /* woodblock */
 {100,104,100,96,{0,4,2,8},{0,1,2,3},{0,0,0,1}}, /* glockenspiel */
 {108,110,60,56,{8,0,6,2},{0,2,1,3},{0,0,0,1}}, /* xylophone */
 {100,102,100,96,{0,5,2,6},{0,1,2,3},{0,0,1,0}}, /* marimba */
 {98,100,100,96,{0,4,2,5},{0,2,1,3},{0,0,0,0}}, /* vibraphone */
 {106,100,100,96,{12,0,6,0},{0,0,2,1},{0,0,0,0}}, /* tubular bells */
 {116,108,100,96,{20,0,10,4},{0,0,0,0},{0,0,0,0}} /* orchestral kit */
};

const orch_instrument_phrase_profile_t *orch_preset_phrase_profile(orch_preset_id_t id)
{
    if ((unsigned)id >= (unsigned)ORCH_PRESET_COUNT) return 0;
    return &s_phrase_profiles[id];
}

int orch_preset_shape_phrase_event(orch_event_t *event, orch_preset_id_t id,
                                   uint8_t phrase_step)
{
    const orch_instrument_phrase_profile_t *p = orch_preset_phrase_profile(id);
    uint32_t gate;
    uint16_t velocity;
    uint8_t base, accent;
    if (!event || !p || event->part >= ORCH_MAX_PARTS) return 0;
    if (event->type != ORCH_EVENT_NOTE_ON) return 1;
    base = event->source == ORCH_EVENT_SOURCE_ARP ? p->arp_velocity : p->sequence_velocity;
    gate = event->source == ORCH_EVENT_SOURCE_ARP ? p->arp_gate : p->sequence_gate;
    accent = p->phrase_accent[phrase_step & 3u];
    velocity = ((uint16_t)event->velocity * base) / 100u;
    velocity = (uint16_t)(velocity + ((uint16_t)velocity * accent) / 127u);
    event->velocity = (uint8_t)(velocity > 127u ? 127u : velocity);
    if (gate > 100u) gate = 100u;
    event->duration_frames = scale_duration_percent(event->duration_frames, gate);
    event->duration_ticks = scale_duration_percent(event->duration_ticks, gate);
    return 1;
}

int orch_preset_apply_downbeat_accent(orch_event_t *event, orch_preset_id_t id)
{
    uint8_t accent = 0u;
    uint16_t velocity;
    if (!event || !orch_preset_get(id)) return 0;
    if (event->type != ORCH_EVENT_NOTE_ON) return 1;
    switch (id) {
    case ORCH_PRESET_FRENCH_HORN:
        accent = 4u;
        event->articulation = ORCH_ARTICULATION_MARCATO;
        break;
    case ORCH_PRESET_TRUMPET:
        accent = 10u;
        event->articulation = ORCH_ARTICULATION_MARCATO;
        break;
    case ORCH_PRESET_TROMBONE:
        accent = 7u;
        event->articulation = ORCH_ARTICULATION_MARCATO;
        break;
    case ORCH_PRESET_TUBA:
        accent = 3u;
        event->articulation = ORCH_ARTICULATION_MARCATO;
        break;
    default: break;
    }
    velocity = (uint16_t)event->velocity +
               ((uint16_t)event->velocity * accent + 50u) / 100u;
    event->velocity = (uint8_t)(velocity > 127u ? 127u : velocity);
    return 1;
}

const orch_instrument_preset_t *orch_preset_get(orch_preset_id_t id)
{
    if ((unsigned)id >= (unsigned)ORCH_PRESET_COUNT) return 0;
    return &s_presets[id];
}

static int preset_adsr_matches(const orch_adsr_t *a,
                                 const orch_adsr_t *b)
{
    return a->attack_ms == b->attack_ms &&
           a->decay_ms == b->decay_ms &&
           a->sustain == b->sustain &&
           a->release_ms == b->release_ms;
}

static int preset_part_sounding(const orch_engine_t *engine, uint8_t part)
{
    uint8_t i;
    for (i = 0u; i < ORCH_MAX_VOICES; ++i)
        if (engine->voices[i].active && engine->voices[i].part == part)
            return 1;
    return 0;
}

int orch_preset_apply(orch_engine_t *engine, uint8_t part, orch_preset_id_t id)
{
    const orch_instrument_preset_t *p = orch_preset_get(id);
    if (!engine || !p || part >= ORCH_MAX_PARTS) return 0;
    /* Active voices cache their instrument model and articulation. Do not
     * let a preset switch make one score part contain two instruments. An
     * idempotent re-apply is harmless and remains accepted. */
    if (preset_part_sounding(engine, part)) {
        return engine->part_kit[part] == (uint8_t)(id == ORCH_PRESET_ORCHESTRAL_KIT) &&
               engine->part_family[part] == (uint8_t)p->family &&
               engine->part_model_profile[part] == p->model_profile &&
               engine->part_breath[part] == p->default_breath &&
               engine->part_pan[part] == p->default_pan &&
               preset_adsr_matches(&engine->part_adsr[part], &p->envelope);
    }
    engine->part_adsr[part] = p->envelope;
    (void)orch_engine_set_part_kit(engine, part, (uint8_t)(id == ORCH_PRESET_ORCHESTRAL_KIT));
    engine->part_family[part] = (uint8_t)p->family;
    engine->part_model_profile[part] = p->model_profile;
    engine->part_breath[part] = p->default_breath;
    orch_engine_set_part_pan(engine, part, p->default_pan);
    return 1;
}

int orch_preset_apply_tonnetz_range(orch_tonnetz_config_t *config,
                                    uint8_t lane, orch_preset_id_t id)
{
    const orch_instrument_preset_t *p = orch_preset_get(id);
    if (!config || !p) return 0;
    if (!orch_tonnetz_set_lane_range(config, lane, p->range_low,
                                     p->range_high, p->range_center)) return 0;
    return orch_tonnetz_set_lane_role(config, lane, p->role);
}


/* Scale an event duration without overflowing the 32-bit product.
 * This is preparation-time arithmetic; the audio callback is unaffected. */
static uint32_t scale_duration_percent(uint32_t duration, uint32_t percent)
{
    return (duration / 100u) * percent +
           ((duration % 100u) * percent) / 100u;
}

int orch_preset_prepare_event(orch_event_t *event, orch_preset_id_t id)
{
    const orch_instrument_preset_t *p = orch_preset_get(id);
    uint32_t gate;
    if (!event || !p || event->part >= ORCH_MAX_PARTS) return 0;
    /* NOTE_OFF is paired by note_id and must survive preset changes unchanged. */
    if (event->type != ORCH_EVENT_NOTE_ON) return 1;
    /* Never clamp or octave-shift an impossible instrument note silently. */
    if (event->pitch < p->range_low || event->pitch > p->range_high) return 0;
    event->articulation = (uint8_t)p->default_articulation;
    gate = p->articulation_gate_percent;
    if (gate > 100u) gate = 100u;
    event->duration_frames = scale_duration_percent(event->duration_frames, gate);
    event->duration_ticks = scale_duration_percent(event->duration_ticks, gate);
    return 1;
}

int orch_preset_note_on(orch_engine_t *engine, uint32_t note_id, uint8_t pitch,
                        uint8_t velocity, uint8_t part, orch_preset_id_t id)
{
    const orch_instrument_preset_t *p = orch_preset_get(id);
    if (!p || !orch_preset_apply(engine, part, id)) return 0;
    return orch_engine_note_on_articulated(engine, note_id, pitch, velocity,
                                           part, 0xffu, p->family,
                                           p->default_articulation);
}
