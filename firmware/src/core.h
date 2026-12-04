/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Basis core: the sizes and the few shared values every other file uses.
 * Everything here is deliberately small; grow it as your firmware grows. */
#include <stdint.h>

/* ------------------------------------------------------------ audio --- */
#define FS 44100                 /* nominal sample rate (the I2S clock runs at ~44,117.6 Hz) */
#define HALF_FRAMES 128          /* I2S half buffer: 2.9 ms; one audio interrupt renders one half */
/* BLE-MIDI lifecycle exposed to the GLO/BLE page. Mode is deliberately not persisted:
   * every boot starts Off until the user explicitly enables the radio. */
enum { BLE_APP_OFF = 0, BLE_APP_DEVICE = 1, BLE_APP_HOST = 2, BLE_APP_AUTO = 3 };   /* (AUTO: ON, ble_app.c) */
enum { BLE_APP_ST_OFF = 0, BLE_APP_ST_ADVERTISING, BLE_APP_ST_SCANNING,
       BLE_APP_ST_CONNECTING, BLE_APP_ST_CONNECTED, BLE_APP_ST_READY, BLE_APP_ST_ERROR };
void ble_app_init(void);
int ble_app_set_mode(uint8_t mode);
uint8_t ble_app_mode(void);
int ble_app_clock(void);
int ble_app_sync_ms(int step);
int ble_app_sync_adj(int set, int v);               /* SYNC's own offset (the settings), ms */
int ble_app_sync_hawk_on(void);                    /* SYNC measured: another HAWK CHUA answers */                    /* SYNC: this FM-1's sound held back for the one following its clock, ms after the step; -1 none */                          /* the clock set at the radio's start: 0 stock, 1 set, -1 failed, 9 not started */
int ble_app_name(char name[24]);                    /* the name this FM-1 is seen as (DEVICE); -1 none */
uint8_t ble_app_status(void);
int ble_app_scan_start(void);
uint8_t ble_app_scan_count(void);
int ble_app_scan_device(uint8_t index, char name[24], int *rssi);
int ble_app_connect(uint8_t index);
void ble_app_disconnect(void);
void ble_app_task(void);

#define CTL 32                   /* frames per block: keys and MIDI are handled once a block (~0.7 ms) */
#define NVOICE 4                 /* synth voices (synth.c): 4, as the FX resonators / waveguides (one a note): the CPU */

/* --------------------------------------------------------- keyboard --- */
#define NKEYS 27u                /* the note keys: bit n of fm1_in.notes, 0 = F3 .. 26 = G5 */
#define KEY_BASE_NOTE 53         /* key 0 at octave 0: F3 = MIDI note 53 */
#define OCT_MIN (-3)
#define OCT_MAX 3

/* ----------------------------------------------------------- system --- */
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")   /* slot store before the index update */
static volatile uint32_t fm1_ms;  /* milliseconds since boot (TIMER4-based, TIMER5 ISR in main.c) */
static volatile uint32_t audio_sample_clock; /* absolute CTL-block sample position, advanced by keys_block_ */

/* boot-loop guard (main.c): two boots in a row that die in the first 30 s -> UBOOT */
#define BOOTGUARD_MAGIC 0x42475244u
struct { uint32_t magic, failed, pending; } bootguard __attribute__((section(".noinit")));

static inline int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }


#include "sys.h"                 /* the shared state (HAWK CHUA's own) */
