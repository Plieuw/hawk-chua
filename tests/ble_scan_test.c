/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include <string.h>
#include "../firmware/src/ble/ble_scan.c"

static unsigned failures;

static void check(const char *name, int ok)
{
    printf("  %s %s\n", ok ? "ok" : "FAIL", name);
    if (!ok) failures++;
}

static uint32_t make_pdu(uint8_t *pdu, uint8_t type, const uint8_t addr[6],
                         const uint8_t *ad, uint32_t ad_n)
{
    pdu[0] = type;                         /* public address, ADV_IND or SCAN_RSP */
    pdu[1] = (uint8_t)(6u + ad_n);
    memcpy(pdu + 2, addr, 6);
    memcpy(pdu + 8, ad, ad_n);
    return 8u + ad_n;
}

static uint32_t make_midi_ad(uint8_t *ad, int with_flags)
{
    uint32_t n = 0;
    if (with_flags) {
        ad[n++] = 2; ad[n++] = 0x01; ad[n++] = 0x06;
    }
    ad[n++] = 17; ad[n++] = 0x07;
    memcpy(ad + n, BLE_UUID_MIDI_SVC, 16);
    n += 16;
    return n;
}

static uint32_t make_name_ad(uint8_t *ad, uint8_t type, const char *name)
{
    uint32_t n = (uint32_t)strlen(name);
    ad[0] = (uint8_t)(n + 1u);
    ad[1] = type;
    memcpy(ad + 2, name, n);
    return n + 2u;
}

int main(void)
{
    struct ble_scan_tab tab = {0};
    struct ble_ad ad;
    uint8_t pdu[40], data[40], idx[BLE_SCAN_N], addr[6] = {1,2,3,4,5,6};
    uint32_t n, i, count, pdu_n;
    char long_name[] = "Keys Plus";

    /* Parser: flags and the exact 128-bit BLE-MIDI service UUID. */
    n = make_midi_ad(data, 1);
    ble_ad_parse(data, n, &ad);
    check("AD parser finds flags and BLE-MIDI UUID", ad.has_flags && ad.flags == 6u && ad.midi && !ad.bad);

    data[0] = 18; data[1] = 0x07;          /* malformed: 17-byte field exceeds its 18-byte bound */
    memset(data + 2, 0, 16);
    ble_ad_parse(data, 4, &ad);
    check("AD parser rejects truncated service UUID field", ad.bad && !ad.midi);

    /* A MIDI advertiser is listed; a scan response supplies its human-readable name. */
    ble_scan_clear(&tab);
    n = make_midi_ad(data, 1);
    pdu_n = make_pdu(pdu, 0x00, addr, data, n);
    ble_scan_add(&tab, pdu, pdu_n, 0x1210u, 1000u);
    count = ble_scan_list(&tab, idx);
    check("ADV_IND with MIDI UUID is listed", count == 1u && tab.e[idx[0]].midi);
    check("advertiser address and RSSI are retained",
          !memcmp(tab.e[idx[0]].addr, addr, 6) && tab.e[idx[0]].rssi == 0x1210u);

    n = make_name_ad(data, 0x08, "Key");
    pdu_n = make_pdu(pdu, 0x04, addr, data, n);
    ble_scan_add(&tab, pdu, pdu_n, 0x1210u, 1010u);
    check("short scan-response name is stored", !strcmp(tab.e[idx[0]].name, "Key"));

    n = make_name_ad(data, 0x09, long_name);
    pdu_n = make_pdu(pdu, 0x04, addr, data, n);
    ble_scan_add(&tab, pdu, pdu_n, 0x1210u, 1020u);
    check("complete name replaces shortened name", !strcmp(tab.e[idx[0]].name, "Keys Plus"));

    n = make_name_ad(data, 0x08, "Wrong");
    pdu_n = make_pdu(pdu, 0x04, addr, data, n);
    ble_scan_add(&tab, pdu, pdu_n, 0x1210u, 1030u);
    check("shortened name cannot replace complete name", !strcmp(tab.e[idx[0]].name, "Keys Plus"));

    /* A scan response alone cannot create a device, and non-connectable adverts are ignored. */
    ble_scan_clear(&tab);
    n = make_name_ad(data, 0x09, "Orphan");
    pdu_n = make_pdu(pdu, 0x04, addr, data, n);
    ble_scan_add(&tab, pdu, pdu_n, 0x1000u, 2000u);
    check("orphan scan response is ignored", ble_scan_list(&tab, idx) == 0u && tab.reports == 1u);
    n = make_midi_ad(data, 1);
    pdu_n = make_pdu(pdu, 0x02, addr, data, n); /* ADV_NONCONN_IND */
    ble_scan_add(&tab, pdu, pdu_n, 0x1000u, 2010u);
    check("non-connectable advertisement is ignored", ble_scan_list(&tab, idx) == 0u && tab.ignored_type == 1u);

    /* An unconfirmed connectable advertiser is upgraded when its scan response carries the service UUID. */
    ble_scan_clear(&tab);
    data[0] = 2; data[1] = 0x01; data[2] = 0x06;
    pdu_n = make_pdu(pdu, 0x00, addr, data, 3);
    ble_scan_add(&tab, pdu, pdu_n, 0x1010u, 3000u);
    check("advertiser without UUID stays unconfirmed", ble_scan_list(&tab, idx) == 0u);
    n = make_midi_ad(data, 0);
    pdu_n = make_pdu(pdu, 0x04, addr, data, n);
    ble_scan_add(&tab, pdu, pdu_n, 0x1010u, 3010u);
    check("scan response upgrades advertiser to BLE-MIDI", ble_scan_list(&tab, idx) == 1u);

    /* The table is bounded, protects recently seen MIDI entries, then evicts the stalest after 2 s. */
    ble_scan_clear(&tab);
    for (i = 0; i < BLE_SCAN_N; i++) {
        uint8_t a[6] = {0,0,0,0,0,(uint8_t)(10u+i)};
        n = make_midi_ad(data, 1);
        pdu_n = make_pdu(pdu, 0x00, a, data, n);
        ble_scan_add(&tab, pdu, pdu_n, 0x1010u, 4000u + a[5]);
    }
    {
        uint8_t a[6] = {0,0,0,0,0,99};
        n = make_midi_ad(data, 1);
        pdu_n = make_pdu(pdu, 0x00, a, data, n);
        ble_scan_add(&tab, pdu, pdu_n, 0x1010u, 4010u);
        check("full table does not evict a recently heard MIDI device", tab.dropped_full == 1u);
        ble_scan_add(&tab, pdu, pdu_n, 0x1010u, 7000u);
        check("stale MIDI slot is reused after two seconds", tab.dropped_full == 1u && ble_scan_list(&tab, idx) == BLE_SCAN_N);
    }
    ble_scan_age(&tab, 20000u);
    check("expired devices leave the visible list", ble_scan_list(&tab, idx) == 0u);

    printf("%s (%u failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
