/* SPDX-License-Identifier: GPL-3.0-only */
/* LIMINAL basis: what the main loop and the audio interrupt share. Single writer per field:
 *   main loop writes:  octave, master_q12, batt_raw, cpu2, page, view
 *   audio ISR writes:  last_note, last_vel, voices, cpu_q8, ev_count
 * Keep it small: every field here is a promise between two threads. */
static volatile struct {
    int8_t octave;               /* OCT- / OCT+: -3..+3 */
    uint16_t master_q12;         /* MASTER pot: 0..4096 */
    uint8_t last_note, last_vel; /* the last note started (keys or MIDI); 0xFF = none yet */
    uint8_t voices;              /* voices sounding */
    uint32_t cpu_q8;             /* audio load, 256 = 100 % */
    int32_t batt_raw;            /* battery ADC, smoothed (main loop) */
    uint8_t cpu2;                /* the second core: 1 on (always started at power-on), 0 when it stopped answering */
    uint8_t page;                /* ui.c: the screen's page (0 only, for now) */
    uint32_t ev_count;           /* events.c: events dispatched since power-on (the screen shows it moving) */
    uint8_t midi_trs, midi_usb;  /* keys.c: TRS in on; USB 0 off 1 in 2 out 3 both */
    uint8_t midi_rx, midi_tx;    /* keys.c: RX channel 0 omni, 1..16; TX channel 0..15 */
} sys = {.octave = 0, .master_q12 = 2048, .last_note = 0xFF, .cpu2 = 1,
         .midi_trs = 1, .midi_usb = 3, .midi_rx = 0, .midi_tx = 0};
