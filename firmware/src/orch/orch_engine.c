/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_engine.h"
#include "orch_reverb.h"
#include <stddef.h>
#include "orch_string.h"

static const uint32_t s_note_inc[128] = {
    796254u, /* 0 */
    843601u, /* 1 */
    893765u, /* 2 */
    946911u, /* 3 */
    1003217u, /* 4 */
    1062871u, /* 5 */
    1126073u, /* 6 */
    1193033u, /* 7 */
    1263974u, /* 8 */
    1339134u, /* 9 */
    1418763u, /* 10 */
    1503127u, /* 11 */
    1592507u, /* 12 */
    1687203u, /* 13 */
    1787529u, /* 14 */
    1893821u, /* 15 */
    2006434u, /* 16 */
    2125742u, /* 17 */
    2252146u, /* 18 */
    2386065u, /* 19 */
    2527948u, /* 20 */
    2678268u, /* 21 */
    2837526u, /* 22 */
    3006254u, /* 23 */
    3185015u, /* 24 */
    3374406u, /* 25 */
    3575058u, /* 26 */
    3787642u, /* 27 */
    4012867u, /* 28 */
    4251485u, /* 29 */
    4504291u, /* 30 */
    4772130u, /* 31 */
    5055896u, /* 32 */
    5356535u, /* 33 */
    5675051u, /* 34 */
    6012507u, /* 35 */
    6370030u, /* 36 */
    6748811u, /* 37 */
    7150117u, /* 38 */
    7575285u, /* 39 */
    8025735u, /* 40 */
    8502970u, /* 41 */
    9008582u, /* 42 */
    9544261u, /* 43 */
    10111792u, /* 44 */
    10713070u, /* 45 */
    11350103u, /* 46 */
    12025015u, /* 47 */
    12740059u, /* 48 */
    13497623u, /* 49 */
    14300233u, /* 50 */
    15150569u, /* 51 */
    16051469u, /* 52 */
    17005939u, /* 53 */
    18017165u, /* 54 */
    19088521u, /* 55 */
    20223584u, /* 56 */
    21426141u, /* 57 */
    22700205u, /* 58 */
    24050030u, /* 59 */
    25480119u, /* 60 */
    26995246u, /* 61 */
    28600467u, /* 62 */
    30301139u, /* 63 */
    32102938u, /* 64 */
    34011878u, /* 65 */
    36034330u, /* 66 */
    38177043u, /* 67 */
    40447168u, /* 68 */
    42852281u, /* 69 */
    45400411u, /* 70 */
    48100060u, /* 71 */
    50960238u, /* 72 */
    53990491u, /* 73 */
    57200933u, /* 74 */
    60602278u, /* 75 */
    64205876u, /* 76 */
    68023757u, /* 77 */
    72068660u, /* 78 */
    76354085u, /* 79 */
    80894335u, /* 80 */
    85704563u, /* 81 */
    90800821u, /* 82 */
    96200119u, /* 83 */
    101920476u, /* 84 */
    107980983u, /* 85 */
    114401866u, /* 86 */
    121204555u, /* 87 */
    128411753u, /* 88 */
    136047513u, /* 89 */
    144137319u, /* 90 */
    152708170u, /* 91 */
    161788671u, /* 92 */
    171409126u, /* 93 */
    181601643u, /* 94 */
    192400238u, /* 95 */
    203840952u, /* 96 */
    215961966u, /* 97 */
    228803732u, /* 98 */
    242409110u, /* 99 */
    256823506u, /* 100 */
    272095026u, /* 101 */
    288274639u, /* 102 */
    305416341u, /* 103 */
    323577341u, /* 104 */
    342818251u, /* 105 */
    363203285u, /* 106 */
    384800477u, /* 107 */
    407681904u, /* 108 */
    431923931u, /* 109 */
    457607465u, /* 110 */
    484818220u, /* 111 */
    513647012u, /* 112 */
    544190053u, /* 113 */
    576549277u, /* 114 */
    610832681u, /* 115 */
    647154683u, /* 116 */
    685636503u, /* 117 */
    726406571u, /* 118 */
    769600953u, /* 119 */
    815363807u, /* 120 */
    863847862u, /* 121 */
    915214929u, /* 122 */
    969636441u, /* 123 */
    1027294024u, /* 124 */
    1088380105u, /* 125 */
    1153098554u, /* 126 */
    1221665363u /* 127 */
};

static uint32_t ms_samples(uint16_t ms)
{
    uint32_t n = ((uint32_t)ms * ORCH_SAMPLE_RATE) / 1000u;
    return n ? n : 1u;
}

/* Four deterministic seating positions per part. This is orchestral
 * player placement, not an audio effect: no delay, modulation or extra DSP. */
static uint8_t player_pan(uint8_t base, uint8_t player)
{
    static const int8_t spread[4] = { -9, -3, 3, 9 };
    int16_t pan;
    if (player >= 32u) return base;
    pan = (int16_t)base + spread[player & 3u];
    if (pan < 0) pan = 0;
    if (pan > 127) pan = 127;
    return (uint8_t)pan;
}

static int16_t sat16(int32_t x)
{
    if (x > 32767) return 32767;
    if (x < -32768) return -32768;
    return (int16_t)x;
}

static int32_t mul_q15(int32_t a, int32_t b)
{
    return (a * b) >> 15;
}

static void env_begin_release(orch_voice_t *v)
{
    if (!v->active || v->stage == ORCH_ENV_RELEASE) return;
    v->env_step = (v->env_level + v->release_samples - 1u) /
                  v->release_samples;
    if (!v->env_step) v->env_step = 1u;
    v->stage = ORCH_ENV_RELEASE;
}

static void env_tick(orch_voice_t *v)
{
    uint32_t target;
    if (v->stage == ORCH_ENV_ATTACK) {
        v->env_level += v->env_step;
        if (v->env_level >= 32767u) {
            v->env_level = 32767u;
            v->stage = ORCH_ENV_DECAY;
            v->env_step = v->decay_step;
            if (!v->env_step) v->env_step = 1u;
        }
    } else if (v->stage == ORCH_ENV_DECAY) {
        target = v->sustain_level;
        if (v->env_level <= target + v->env_step) {
            v->env_level = target;
            if (v->family == ORCH_FAMILY_PERCUSSION && target == 0u) {
                v->stage = ORCH_ENV_OFF;
                v->active = 0u;
            } else {
                v->stage = ORCH_ENV_SUSTAIN;
            }
        } else {
            v->env_level -= v->env_step;
        }
    } else if (v->stage == ORCH_ENV_RELEASE) {
        if (v->env_level <= v->env_step) {
            v->env_level = 0u;
            v->stage = ORCH_ENV_OFF;
            v->active = 0u;
        } else {
            v->env_level -= v->env_step;
        }
    }
}

static int16_t triangle(uint32_t phase)
{
    uint16_t p = (uint16_t)(phase >> 16);
    int32_t x = (p < 32768u) ? ((int32_t)p * 2 - 32768) :
                              (98303 - (int32_t)p * 2);
    return (int16_t)x;
}

/* CC74 response is profile-specific and evaluated only at NOTE_ON/control rate.
 * Percussion deliberately ignores wavetable morph; winds respond more than
 * strings, while brass profiles have a stronger register-dependent opening. */
static uint8_t timbre_sensitivity_for(uint8_t profile)
{
    static const uint8_t sensitivity[ORCH_MODEL_PROFILE_COUNT] = {
        58u, 50u, 46u, 40u, /* violin, viola, cello, contrabass */
        82u, 88u, 72u, 62u, 54u, /* flute, piccolo, oboe, clarinet, bassoon */
        68u, 96u, 82u, 58u, /* horn, trumpet, trombone, tuba */
        0u, 0u, 0u, 0u, 0u, /* timpani, snare, bass drum, cymbal, triangle */
        0u, 0u, 0u, 0u, 0u, /* tam-tam, tambourine, woodblock, glockenspiel, xylophone */
        0u, 0u, 0u, 0u, 0u /* marimba, vibraphone, tubular bells, harp, harpsichord */
    };
    return profile < ORCH_MODEL_PROFILE_COUNT ? sensitivity[profile] : 64u;
}

static uint8_t timbre_mix_for(uint8_t base, uint8_t profile, uint8_t value)
{
    int16_t offset = (int16_t)(((int16_t)value - 64) *
                               (int16_t)timbre_sensitivity_for(profile)) / 127;
    int16_t mix = (int16_t)base + offset;
    if (mix < 0) mix = 0;
    if (mix > 255) mix = 255;
    return (uint8_t)mix;
}

/* Shared read-only noise spectrum. Each voice advances a cheap phase word;
 * no per-sample xorshift chain or per-voice noise table is required. */
static const int16_t s_noise_table[64] = {
    -30112, 1187, 22641, -15872, 7412, -24891, 19432, -3921,
    28765, -11203, 521, 16384, -21976, 9345, -2741, 24512,
    -17654, 6088, -32700, 13821, 20117, -9044, 2789, -19231,
    15432, -612, 23901, -13245, 8701, -26112, 10987, -4488,
    31221, -14776, 3561, -23004, 17891, -7332, 12890, -29876,
    4892, 21455, -10411, 665, -18542, 26701, -5210, 14276,
    -2490, 19561, -16112, 3022, -28701, 11654, 23109, -8211,
    17342, -20555, 917, 25110, -12678, 4821, -27455, 13409
};

/* Four compact, read-only string spectra. Profile selection happens once
 * per active voice sample; interpolation is shared and bounded. */
static const int16_t s_string_violin[32] = {
    0,6200,12100,17400,21800,25100,27200,28000,
    27400,25600,22600,18700,14100,9000,3900,-900,
    -5600,-9500,-12500,-14400,-15000,-14400,-12800,-10300,
    -7400,-4200,-1100,1500,3500,4400,3900,2200
};
static const int16_t s_string_viola[32] = {
    0,7600,14200,19500,23100,24600,23800,21000,
    16600,11100,5200,-700,-6300,-11000,-14300,-15600,
    -14800,-12200,-8500,-4400,-300,3100,5600,6900,
    6700,5200,2900,300,-1800,-3100,-3300,-2100
};
static const int16_t s_string_cello[32] = {
    0,9400,17400,23000,24800,22500,16900,9200,
    1200,-5600,-10100,-11600,-9800,-6100,-1700,2200,
    5000,6900,7400,6400,4300,1600,-1200,-3500,
    -4800,-4900,-3900,-2100,0,1700,2700,2600
};
static const int16_t s_string_bass[32] = {
    0,11200,19400,22500,19300,11600,2400,-6500,
    -11900,-12300,-7600,-500,5600,8600,7600,3500,
    -1800,-5700,-7600,-6800,-3900,-300,3100,5000,
    5200,3700,1000,-1700,-3400,-3900,-2900,-1200
};
/* string_violin low-register spectrum, offline-shaped from its own profile. */
static const int16_t s_string_violin_low[32] = {
    1940, 6857, 12347, 17380, 21642, 24853, 26903, 27671,
    27103, 25320, 22391, 18552, 14024, 9032, 4003, -802,
    -5379, -9239, -12201, -14090, -14746, -14244, -12746, -10411,
    -7619, -4563, -1582, 961, 2914, 3880, 3715, 2635
};
/* string_violin high-register spectrum, offline-shaped from its own profile. */
static const int16_t s_string_violin_high[32] = {
    -1631, 5906, 11962, 17453, 21909, 25268, 27385, 28216,
    27579, 25781, 22725, 18793, 14150, 8975, 3825, -940,
    -5748, -9659, -12690, -14601, -15167, -14498, -12846, -10224,
    -7274, -3972, -795, 1844, 3886, 4787, 4055, 2048
};
/* string_viola low-register spectrum, offline-shaped from its own profile. */
static const int16_t s_string_viola_low[32] = {
    1461, 7854, 13982, 18947, 22336, 23738, 23006, 20355,
    16166, 10915, 5220, -500, -5878, -10383, -13523, -14818,
    -14167, -11847, -8454, -4614, -779, 2465, 4853, 6108,
    6020, 4753, 2744, 481, -1361, -2449, -2455, -1178
};
/* string_viola high-register spectrum, offline-shaped from its own profile. */
static const int16_t s_string_viola_high[32] = {
    -1172, 7546, 14357, 19877, 23594, 25165, 24303, 21408,
    16870, 11206, 5183, -816, -6564, -11386, -14807, -16110,
    -15214, -12423, -8522, -4267, 13, 3501, 6073, 7416,
    7140, 5489, 3003, 179, -2080, -3498, -3849, -2614
};
/* string_cello low-register spectrum, offline-shaped from its own profile. */
static const int16_t s_string_cello_low[32] = {
    2386, 9608, 16708, 21630, 23241, 21163, 16076, 9070,
    1729, -4575, -8794, -10293, -8919, -5736, -1836, 1732,
    4405, 6156, 6641, 5778, 3900, 1449, -1084, -3173,
    -4364, -4481, -3584, -1964, -44, 1573, 2665, 2836
};
/* string_cello high-register spectrum, offline-shaped from its own profile. */
static const int16_t s_string_cello_high[32] = {
    -2146, 9432, 17850, 23959, 25843, 23396, 17442, 9278,
    838, -6280, -10968, -12484, -10366, -6317, -1583, 2530,
    5372, 7386, 7894, 6800, 4549, 1694, -1288, -3722,
    -5098, -5172, -4111, -2170, 47, 1842, 2745, 2709
};
/* string_bass low-register spectrum, offline-shaped from its own profile. */
static const int16_t s_string_bass_low[32] = {
    1890, 10643, 17694, 20303, 17591, 10888, 2674, -5147,
    -9977, -10462, -6647, -720, 4506, 7124, 6367, 2927,
    -1547, -5010, -6681, -6055, -3598, -436, 2532, 4267,
    4494, 3231, 961, -1344, -2817, -3194, -2227, -529
};
/* string_bass high-register spectrum, offline-shaped from its own profile. */
static const int16_t s_string_bass_high[32] = {
    -1735, 11729, 20573, 24063, 20465, 12060, 2231, -7441,
    -13231, -13591, -8249, -307, 6381, 9645, 8450, 3888,
    -2026, -6181, -8254, -7318, -4095, -209, 3502, 5500,
    5681, 4031, 1019, -1943, -3788, -4350, -3334, -1467
};
/* wind_flute low-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_flute_low[32] = {
    1515, 5738, 10433, 14833, 18710, 21804, 23926, 24874,
    24515, 22987, 20537, 17296, 13458, 9238, 4967, 786,
    -3177, -6733, -9682, -11824, -12907, -12789, -11616, -9652,
    -7127, -4462, -1951, 180, 1680, 2318, 2216, 1609
};
/* wind_flute high-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_flute_high[32] = {
    -1260, 4953, 10067, 14806, 18861, 22132, 24374, 25418,
    24980, 23328, 20799, 17464, 13526, 9168, 4857, 652,
    -3372, -6999, -10033, -12277, -13399, -13140, -11757, -9575,
    -6757, -3868, -1218, 1040, 2548, 2979, 2379, 1026
};
/* wind_piccolo low-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_piccolo_low[32] = {
    1824, 8458, 15100, 20578, 24080, 25013, 23052, 18549,
    12191, 4935, -2325, -8768, -13387, -15243, -13864, -9688,
    -3856, 2127, 7307, 10835, 12524, 12036, 9553, 5712,
    1522, -2284, -4852, -5736, -4931, -3096, -921, 858
};
/* wind_piccolo high-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_piccolo_high[32] = {
    -1621, 8170, 15575, 21961, 25915, 27155, 24938, 19956,
    12854, 4882, -3093, -10290, -15558, -17668, -15921, -10866,
    -3902, 2916, 8797, 12577, 14467, 13794, 10784, 6169,
    1313, -3151, -6107, -7002, -5864, -3537, -1189, 845
};
/* wind_oboe low-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_oboe_low[32] = {
    2063, 11376, 19100, 22779, 20490, 13503, 4373, -4776,
    -10909, -13001, -10370, -4738, 2080, 7547, 10527, 10916,
    8292, 3085, -2746, -7535, -9959, -9420, -6330, -1934,
    2430, 5585, 6745, 5689, 3192, 551, -1128, -977
};
/* wind_oboe high-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_oboe_high[32] = {
    -1776, 12245, 21769, 26941, 23873, 15153, 4275, -7044,
    -14061, -16565, -12737, -5682, 3002, 9496, 12794, 13399,
    10338, 3757, -3355, -9171, -12059, -11240, -7277, -1862,
    3397, 7137, 8370, 6738, 3201, -344, -2926, -3284
};
/* wind_clarinet low-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_clarinet_low[32] = {
    1752, 7734, 13927, 18907, 22202, 23201, 21475, 17193,
    11187, 4301, -2608, -8803, -13387, -15627, -15043, -11818,
    -6698, -1015, 4211, 8358, 10619, 10629, 8594, 5334,
    1802, -1376, -3568, -4400, -3680, -2035, -174, 1108
};
/* wind_clarinet high-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_clarinet_high[32] = {
    -1535, 7294, 14382, 20063, 23837, 25194, 23337, 18518,
    11859, 4298, -3242, -10108, -15219, -17738, -16964, -13119,
    -7017, -479, 5337, 10086, 12576, 12408, 9748, 5751,
    1620, -2087, -4623, -5569, -4533, -2418, -339, 982
};
/* wind_bassoon low-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_bassoon_low[32] = {
    1153, 4630, 8475, 12101, 15287, 17803, 19535, 20341,
    19962, 18501, 16081, 12891, 9233, 5517, 1976, -1207,
    -3958, -6058, -7455, -8068, -7830, -6831, -5248, -3290,
    -1246, 483, 1758, 2475, 2571, 2075, 1297, 746
};
/* wind_bassoon high-register spectrum, offline-shaped from its own profile. */
static const int16_t s_wind_bassoon_high[32] = {
    -921, 3996, 8203, 12120, 15476, 18128, 19960, 20941,
    20512, 18992, 16439, 13071, 9168, 5324, 1684, -1513,
    -4356, -6447, -7855, -8451, -8113, -6947, -5177, -2985,
    -675, 1167, 2482, 3181, 3124, 2306, 977, -110
};

static const int16_t s_wind_flute[32] = {
    0,5200,10200,14800,18800,22000,24200,25200,
    24800,23200,20700,17400,13500,9200,4900,700,
    -3300,-6900,-9900,-12100,-13200,-13000,-11700,-9600,
    -6900,-4100,-1500,700,2200,2700,2300,1200
};
static const int16_t s_wind_piccolo[32] = {
    0,8200,15400,21400,25200,26300,24200,19400,
    12600,4900,-2800,-9700,-14700,-16700,-15100,-10400,
    -3900,2600,8200,11900,13700,13100,10300,6000,
    1400,-2800,-5600,-6500,-5500,-3400,-1100,700
};
static const int16_t s_wind_reed[32] = {
    0,11800,20700,25200,22500,14500,4300,-6100,
    -12800,-15100,-11800,-5300,2600,8700,11900,12400,
    9500,3500,-3100,-8500,-11200,-10500,-6900,-1900,
    3000,6500,7700,6300,3200,0,-2200,-2400
};
static const int16_t s_wind_bassoon[32] = {
    0,4200,8300,12100,15400,18000,19800,20700,
    20300,18800,16300,13000,9200,5400,1800,-1400,
    -4200,-6300,-7700,-8300,-8000,-6900,-5200,-3100,
    -900,900,2200,2900,2900,2200,1100,200
};
static const int16_t s_wind_clarinet[32] = {
    0,7400,14200,19600,23200,24400,22600,18000,
    11600,4300,-3000,-9600,-14500,-16900,-16200,-12600,
    -6900,-700,4900,9400,11800,11700,9300,5600,
    1700,-1800,-4200,-5100,-4200,-2300,-300,900
};

static const int16_t s_brass_horn[32] = {
    0,8600,15800,21000,23000,21100,16500,10300,
    3600,-2500,-7300,-9600,-9000,-6500,-3000,500,
    3400,5100,5200,3900,1700,-600,-2500,-3300,
    -2900,-1700,-200,1100,1900,2100,1600,700
};
static const int16_t s_brass_trumpet[32] = {
    0,13200,23000,27000,21300,9400,-3200,-13200,
    -17700,-15100,-7000,2700,10800,14300,11900,5400,
    -2200,-8500,-10800,-8800,-4200,1300,5800,7600,
    6500,3500,0,-2600,-3900,-3400,-1800,0
};
/* brass_horn low-register spectrum. */
static const int16_t s_brass_horn_low[32] = {
    2029, 8777, 15226, 19837, 21607, 19970, 15806, 10099,
    3895, -1811, -6245, -8460, -8149, -6050, -2986, 163,
    2785, 4335, 4489, 3390, 1491, -546, -2204, -2936,
    -2628, -1595, -258, 940, 1745, 2030, 1831, 1422
};
/* brass_horn high-register spectrum. */
static const int16_t s_brass_horn_high[32] = {
    -1751, 8630, 16176, 21805, 23950, 21845, 16942, 10426,
    3396, -2940, -8009, -10372, -9553, -6784, -2992, 729,
    3808, 5614, 5667, 4234, 1819, -644, -2721, -3557,
    -3087, -1761, -151, 1232, 2019, 2201, 1476, 350
};
/* brass_trumpet low-register spectrum. */
static const int16_t s_brass_trumpet_low[32] = {
    2391, 12534, 20871, 23898, 19087, 8892, -2198, -11042,
    -15058, -13015, -6226, 2119, 9098, 12151, 10247, 4763,
    -1804, -7218, -9313, -7761, -3836, 917, 4832, 6497,
    5698, 3206, 241, -2055, -3151, -2751, -1242, 526
};
/* brass_trumpet high-register spectrum. */
static const int16_t s_brass_trumpet_high[32] = {
    -2221, 13705, 24185, 29000, 22617, 9619, -3867, -14542,
    -19361, -16383, -7429, 3089, 11882, 15668, 12910, 5751,
    -2465, -9339, -11743, -9411, -4402, 1562, 6425, 8296,
    6974, 3661, -192, -2926, -4382, -3745, -2140, -80
};
/* brass_trombone low-register spectrum. */
static const int16_t s_brass_trombone_low[32] = {
    1784, 10217, 17776, 22224, 22004, 17033, 8837, 468,
    -6524, -10698, -10884, -7488, -2113, 3119, 6615, 7683,
    5999, 2315, -1896, -5443, -7019, -6112, -3214, 424,
    3509, 5109, 4696, 2660, 91, -1967, -2625, -1379
};
/* brass_trombone high-register spectrum. */
static const int16_t s_brass_trombone_high[32] = {
    -1522, 10638, 19812, 25582, 25364, 19358, 9048, -645,
    -8824, -13735, -13604, -9007, -2064, 4459, 8600, 9906,
    7678, 2939, -2245, -6739, -8695, -7452, -3694, 902,
    4677, 6633, 5893, 3074, -397, -3166, -4437, -3137
};
/* brass_tuba low-register spectrum. */
static const int16_t s_brass_tuba_low[32] = {
    2042, 11218, 18667, 21376, 18153, 10537, 1535, -6285,
    -10729, -10798, -6751, -592, 5033, 7843, 7045, 3555,
    -821, -4464, -6113, -5578, -3282, -199, 2412, 4036,
    4327, 3160, 1062, -1083, -2517, -2831, -1915, -242
};
/* brass_tuba high-register spectrum. */
static const int16_t s_brass_tuba_high[32] = {
    -1884, 12355, 21753, 25539, 21268, 11633, 618, -8847,
    -14057, -13850, -8346, -243, 7041, 10505, 9163, 4448,
    -1149, -5737, -7622, -6799, -3821, 162, 3229, 5154,
    5463, 3910, 1117, -1606, -3498, -3912, -3054, -1132
};

static const int16_t s_brass_trombone[32] = {
    0,10400,19000,24200,24000,18400,9000,-200,
    -7900,-12500,-12500,-8400,-2100,3900,7800,9000,
    7000,2700,-2100,-6200,-8000,-6900,-3500,700,
    4200,6000,5400,2900,-200,-2700,-3700,-2500
};
static const int16_t s_brass_tuba[32] = {
    0,11800,20500,23800,20000,11200,1000,-7800,
    -12700,-12600,-7700,-400,6200,9400,8300,4100,
    -1000,-5200,-7000,-6300,-3600,0,2900,4700,
    5000,3600,1100,-1400,-3100,-3500,-2600,-900
};

static const int16_t s_timpani_low[32] = {
    0,7036,13252,18056,21217,22848,23277,22861,
    21850,20343,18342,15849,12937,9756,6477,3216,
    0,-3216,-6477,-9756,-12937,-15849,-18342,-20343,
    -21850,-22861,-23277,-22848,-21217,-18056,-13252,-7036
};

static const int16_t s_timpani[32] = {
    0,7800,14800,20200,23200,23200,20200,14800,
    7800,0,-7800,-14800,-20200,-23200,-23200,-20200,
    -14800,-7800,0,5200,9200,11200,10800,8200,
    4200,0,-4200,-7600,-9200,-8600,-6200,-3000
};

static const int16_t s_timpani_high[32] = {
    0,10353,18512,23090,23949,22078,19028,16188,
    14260,13157,12300,11080,9229,6889,4423,2117,
    0,-2117,-4423,-6889,-9229,-11080,-12300,-13157,
    -14260,-16188,-19028,-22078,-23949,-23090,-18512,-10353
};

static const int16_t s_bass_drum[32] = {
    0,7600,14200,19600,22600,22400,19400,14600,
    9100,3800,-900,-5200,-8500,-10800,-12000,-12100,
    -11300,-9800,-7900,-5800,-3800,-2100,-700,400,
    1200,1600,1700,1500,1100,700,300,0
};
static const int16_t s_triangle[32] = {
    0,19000,28000,25000,12000,-6000,-22000,-30000,
    -26000,-9000,14000,29000,27000,8000,-16000,-30000,
    -24000,2000,24000,30000,19000,-9000,-28000,-27000,
    -7000,18000,30000,22000,-5000,-26000,-29000,-12000
};
static const int16_t s_cymbal[32] = {
    0,24000,-18000,9000,-27000,15000,-5000,28000,
    -21000,4000,-30000,19000,-11000,26000,-2000,-25000,
    17000,-7000,30000,-16000,6000,-28000,13000,-3000,
    25000,-19000,8000,-29000,21000,-12000,27000,-4000
};

/* Catalogue additions: pitched mallets, bells and plucked continuo share the
 * percussion body renderer (one 32-sample table + optional shared noise). */
static const int16_t s_tamtam[32] = {
    18714,17608,8110,6064,8167,9697,11448,6796,
    -3736,-3093,9772,13378,5647,4986,7804,-2121,
    -13798,-8618,3587,6559,3459,-836,-6702,-6888,
    -1180,-5898,-21469,-26000,-17273,-13846,-12549,2213
};
static const int16_t s_tambourine[32] = {
    20648,26000,-2374,-2443,-2975,-5813,11870,6436,
    -15812,-11209,388,2026,-2642,-953,24477,23806,
    -20648,-26000,2374,2443,2975,5813,-11870,-6436,
    15812,11209,-388,-2026,2642,953,-24477,-23806
};
static const int16_t s_woodblock[32] = {
    9387,18052,19282,15792,12231,11397,12637,13522,
    12918,12397,14588,20013,25505,26000,18474,4741,
    -9387,-18052,-19282,-15792,-12231,-11397,-12637,-13522,
    -12918,-12397,-14588,-20013,-25505,-26000,-18474,-4741
};
static const int16_t s_glockenspiel[32] = {
    0,15011,24285,26000,23031,20133,20073,21986,
    23106,21986,20073,20133,23031,26000,24285,15011,
    0,-15011,-24285,-26000,-23031,-20133,-20073,-21986,
    -23106,-21986,-20073,-20133,-23031,-26000,-24285,-15011
};
static const int16_t s_xylophone[32] = {
    0,12855,20469,22022,20715,19447,18000,14885,
    11011,10002,14263,21470,26000,24045,16731,7972,
    0,-7972,-16731,-24045,-26000,-21470,-14263,-10002,
    -11011,-14885,-18000,-19447,-20715,-22022,-20469,-12855
};
static const int16_t s_marimba[32] = {
    0,9216,13162,15409,15885,12889,12767,17393,
    20981,23762,26000,22000,13787,7904,2896,-1030,
    0,1030,-2896,-7904,-13787,-22000,-26000,-23762,
    -20981,-17393,-12767,-12889,-15885,-15409,-13162,-9216
};
static const int16_t s_vibraphone[32] = {
    0,6830,12265,15625,17252,18216,19613,21859,
    24399,26000,25469,22357,17252,11485,6409,2690,
    0,-2690,-6409,-11485,-17252,-22357,-25469,-26000,
    -24399,-21859,-19613,-18216,-17252,-15625,-12265,-6830
};
static const int16_t s_tubular_bells[32] = {
    0,17894,26000,22242,12705,5096,2261,1766,
    470,-1796,-3079,-2502,-1401,-1315,-1909,-1628,
    0,1628,1909,1315,1401,2502,3079,1796,
    -470,-1766,-2261,-5096,-12705,-22242,-26000,-17894
};
static const int16_t s_harp[32] = {
    0,16957,24883,25251,25008,26000,25444,23047,
    21135,19803,17344,14098,11579,9311,6076,2611,
    0,-2611,-6076,-9311,-11579,-14098,-17344,-19803,
    -21135,-23047,-25444,-26000,-25008,-25251,-24883,-16957
};
static const int16_t s_harpsichord[32] = {
    0,26000,23153,20732,23722,20153,21239,21616,
    13826,8700,7895,7806,7617,6328,6712,6381,
    0,-6381,-6712,-6328,-7617,-7806,-7895,-8700,
    -13826,-21616,-21239,-20153,-23722,-20732,-23153,-26000
};

static const int16_t s_plucked_string[32] = {
    0,12000,21000,27000,30000,29000,26000,22000,
    17000,12000,7000,3000,0,-3000,-7000,-12000,
    -17000,-22000,-26000,-29000,-30000,-27000,-21000,-12000,
    0,12000,21000,27000,30000,29000,26000,22000
};

static const int16_t *string_table_region(uint8_t profile, uint8_t region)
{
    switch ((orch_model_profile_t)profile) {
    case ORCH_STRING_PROFILE_VIOLA:
        return region == 0u ? s_string_viola_low :
               (region == 2u ? s_string_viola_high : s_string_viola);
    case ORCH_STRING_PROFILE_CELLO:
        return region == 0u ? s_string_cello_low :
               (region == 2u ? s_string_cello_high : s_string_cello);
    case ORCH_STRING_PROFILE_CONTRABASS:
        return region == 0u ? s_string_bass_low :
               (region == 2u ? s_string_bass_high : s_string_bass);
    case ORCH_STRING_PROFILE_VIOLIN:
    default:
        return region == 0u ? s_string_violin_low :
               (region == 2u ? s_string_violin_high : s_string_violin);
    }
}

static const int16_t *string_table_for(uint8_t profile, uint8_t articulation,
                                       uint8_t pitch)
{
    uint8_t region;
    if (articulation == ORCH_ARTICULATION_PIZZICATO) return s_plucked_string;
    /* Leave a four-semitone overlap on either side of the register seams. */
    region = pitch < 52u ? 0u : (pitch >= 80u ? 2u : 1u);
    return string_table_region(profile, region);
}

static const int16_t *string_secondary_table_for(uint8_t profile,
                                                  uint8_t articulation,
                                                  uint8_t pitch,
                                                  uint8_t *mix)
{
    if (mix) *mix = 0u;
    if (articulation == ORCH_ARTICULATION_PIZZICATO) return 0;
    if (pitch >= 44u && pitch <= 51u) {
        if (mix) *mix = (uint8_t)(((uint16_t)(pitch - 44u) * 255u) / 7u);
        return string_table_region(profile, 1u);
    }
    if (pitch >= 72u && pitch <= 79u) {
        if (mix) *mix = (uint8_t)(((uint16_t)(pitch - 72u) * 255u) / 7u);
        return string_table_region(profile, 2u);
    }
    return 0;
}

static const int16_t *wind_table_for(uint8_t profile, uint8_t pitch)
{
    switch ((orch_model_profile_t)profile) {
    case ORCH_WIND_PROFILE_PICCOLO:
        return pitch < 52u ? s_wind_piccolo_low :
               (pitch >= 80u ? s_wind_piccolo_high : s_wind_piccolo);
    case ORCH_WIND_PROFILE_OBOE:
        return pitch < 52u ? s_wind_oboe_low :
               (pitch >= 80u ? s_wind_oboe_high : s_wind_reed);
    case ORCH_WIND_PROFILE_BASSOON:
        return pitch < 52u ? s_wind_bassoon_low :
               (pitch >= 80u ? s_wind_bassoon_high : s_wind_bassoon);
    case ORCH_WIND_PROFILE_CLARINET:
        return pitch < 52u ? s_wind_clarinet_low :
               (pitch >= 80u ? s_wind_clarinet_high : s_wind_clarinet);
    case ORCH_WIND_PROFILE_FLUTE:
    default:
        return pitch < 52u ? s_wind_flute_low :
               (pitch >= 80u ? s_wind_flute_high : s_wind_flute);
    }
}

static const int16_t *percussion_table_for(uint8_t profile, uint8_t pitch)
{
    switch (profile) {
    case ORCH_PERCUSSION_PROFILE_TIMPANI:
        return pitch < 45u ? s_timpani_low :
               (pitch >= 53u ? s_timpani_high : s_timpani);
    case ORCH_PERCUSSION_PROFILE_BASS_DRUM: return s_bass_drum;
    case ORCH_PERCUSSION_PROFILE_CYMBAL: return s_cymbal;
    case ORCH_PERCUSSION_PROFILE_TRIANGLE: return s_triangle;
    case ORCH_PERCUSSION_PROFILE_TAMTAM: return s_tamtam;
    case ORCH_PERCUSSION_PROFILE_TAMBOURINE: return s_tambourine;
    case ORCH_PERCUSSION_PROFILE_WOODBLOCK: return s_woodblock;
    case ORCH_PERCUSSION_PROFILE_GLOCKENSPIEL: return s_glockenspiel;
    case ORCH_PERCUSSION_PROFILE_XYLOPHONE: return s_xylophone;
    case ORCH_PERCUSSION_PROFILE_MARIMBA: return s_marimba;
    case ORCH_PERCUSSION_PROFILE_VIBRAPHONE: return s_vibraphone;
    case ORCH_PERCUSSION_PROFILE_TUBULAR_BELLS: return s_tubular_bells;
    case ORCH_PERCUSSION_PROFILE_HARP: return s_harp;
    case ORCH_PERCUSSION_PROFILE_HARPSICHORD: return s_harpsichord;
    case ORCH_PERCUSSION_PROFILE_SNARE:
    default: return 0;
    }
}

static const int16_t *brass_table_for(uint8_t profile, uint8_t pitch)
{
    switch ((orch_model_profile_t)profile) {
    case ORCH_BRASS_PROFILE_TRUMPET:
        return pitch < 64u ? s_brass_trumpet_low :
               (pitch >= 72u ? s_brass_trumpet_high : s_brass_trumpet);
    case ORCH_BRASS_PROFILE_TROMBONE:
        return pitch < 52u ? s_brass_trombone_low :
               (pitch >= 72u ? s_brass_trombone_high : s_brass_trombone);
    case ORCH_BRASS_PROFILE_TUBA:
        return pitch < 52u ? s_brass_tuba_low :
               (pitch >= 72u ? s_brass_tuba_high : s_brass_tuba);
    case ORCH_BRASS_PROFILE_HORN:
    default:
        return pitch < 52u ? s_brass_horn_low :
               (pitch >= 72u ? s_brass_horn_high : s_brass_horn);
    }
}

/* A second scan is enabled only in the eight-note overlap around a register
 * seam. Both tables use the same phase accumulator; no detuning or extra voice. */
static const int16_t *wind_secondary_table_for(uint8_t profile, uint8_t pitch,
                                                uint8_t *mix)
{
    if (mix) *mix = 0u;
    if (pitch >= 44u && pitch <= 51u) {
        if (mix) *mix = (uint8_t)(((uint16_t)(pitch - 44u) * 255u) / 7u);
        return wind_table_for(profile, 60u);
    }
    if (pitch >= 72u && pitch <= 79u) {
        if (mix) *mix = (uint8_t)(((uint16_t)(pitch - 72u) * 255u) / 7u);
        return wind_table_for(profile, 90u);
    }
    return 0;
}

static const int16_t *brass_secondary_table_for(uint8_t profile, uint8_t pitch,
                                                 uint8_t *mix)
{
    uint8_t lower = profile == ORCH_BRASS_PROFILE_TRUMPET ? 56u : 44u;
    if (mix) *mix = 0u;
    if (pitch >= lower && pitch < (uint8_t)(lower + 8u)) {
        if (mix) *mix = (uint8_t)(((uint16_t)(pitch - lower) * 255u) / 7u);
        return brass_table_for(profile, 66u);
    }
    if (pitch >= 68u && pitch <= 75u) {
        if (mix) *mix = (uint8_t)(((uint16_t)(pitch - 68u) * 255u) / 7u);
        return brass_table_for(profile, 90u);
    }
    return 0;
}

static uint8_t percussion_noise_mix_for(uint8_t profile)
{
    switch ((orch_model_profile_t)profile) {
    case ORCH_PERCUSSION_PROFILE_SNARE: return 112u;
    case ORCH_PERCUSSION_PROFILE_CYMBAL: return 82u;
    case ORCH_PERCUSSION_PROFILE_BASS_DRUM: return 12u;
    case ORCH_PERCUSSION_PROFILE_TRIANGLE: return 2u;
    case ORCH_PERCUSSION_PROFILE_TAMTAM: return 96u;
    case ORCH_PERCUSSION_PROFILE_TAMBOURINE: return 104u;
    case ORCH_PERCUSSION_PROFILE_WOODBLOCK: return 6u;
    case ORCH_PERCUSSION_PROFILE_GLOCKENSPIEL:
    case ORCH_PERCUSSION_PROFILE_XYLOPHONE:
    case ORCH_PERCUSSION_PROFILE_MARIMBA:
    case ORCH_PERCUSSION_PROFILE_VIBRAPHONE:
    case ORCH_PERCUSSION_PROFILE_TUBULAR_BELLS:
    case ORCH_PERCUSSION_PROFILE_HARP: return 0u;
    case ORCH_PERCUSSION_PROFILE_HARPSICHORD: return 3u;
    case ORCH_PERCUSSION_PROFILE_TIMPANI:
    default: return 5u;
    }
}

static uint16_t percussion_decay_for(uint8_t profile)
{
    switch ((orch_model_profile_t)profile) {
    case ORCH_PERCUSSION_PROFILE_SNARE: return 32620u;
    case ORCH_PERCUSSION_PROFILE_BASS_DRUM: return 32680u;
    case ORCH_PERCUSSION_PROFILE_CYMBAL: return 32744u;
    case ORCH_PERCUSSION_PROFILE_TRIANGLE: return 32732u;
    case ORCH_PERCUSSION_PROFILE_TAMBOURINE: return 32700u;
    case ORCH_PERCUSSION_PROFILE_WOODBLOCK: return 32560u;
    case ORCH_PERCUSSION_PROFILE_XYLOPHONE: return 32730u;
    /* Long-ringing bodies: no extra excitation decay; the preset's ADSR
     * decay alone shapes the tail (see percussion render). */
    case ORCH_PERCUSSION_PROFILE_TAMTAM:
    case ORCH_PERCUSSION_PROFILE_GLOCKENSPIEL:
    case ORCH_PERCUSSION_PROFILE_MARIMBA:
    case ORCH_PERCUSSION_PROFILE_VIBRAPHONE:
    case ORCH_PERCUSSION_PROFILE_TUBULAR_BELLS:
    case ORCH_PERCUSSION_PROFILE_HARP:
    case ORCH_PERCUSSION_PROFILE_HARPSICHORD: return ORCH_EXCITATION_SUSTAIN;
    case ORCH_PERCUSSION_PROFILE_TIMPANI:
    default: return 32720u;
    }
}

/* Instrument-specific onset shaping is resolved once at NOTE_ON.
 * It changes the note envelope only: no extra oscillator, LFO or FX.
 * Divisors are intentionally small integers to keep event-side cost trivial. */
static uint32_t articulation_attack_samples(uint32_t samples,
                                             orch_family_t family,
                                             uint8_t profile,
                                             orch_articulation_t articulation)
{
    uint32_t divisor = 1u;
    if (family == ORCH_FAMILY_PERCUSSION) return samples;
    if (articulation == ORCH_ARTICULATION_MARCATO) {
        if (family == ORCH_FAMILY_STRINGS) {
            divisor = (profile == ORCH_STRING_PROFILE_CELLO ||
                       profile == ORCH_STRING_PROFILE_CONTRABASS) ? 3u : 2u;
        } else if (family == ORCH_FAMILY_WOODWINDS) {
            divisor = (profile == ORCH_WIND_PROFILE_BASSOON ||
                       profile == ORCH_WIND_PROFILE_OBOE) ? 3u : 2u;
        } else {
            divisor = (profile == ORCH_BRASS_PROFILE_TRUMPET ||
                       profile == ORCH_BRASS_PROFILE_TUBA) ? 4u : 3u;
        }
    } else if (articulation == ORCH_ARTICULATION_STACCATO) {
        if (family == ORCH_FAMILY_STRINGS) {
            divisor = (profile == ORCH_STRING_PROFILE_VIOLIN) ? 2u : 3u;
        } else if (family == ORCH_FAMILY_WOODWINDS) {
            divisor = (profile == ORCH_WIND_PROFILE_FLUTE ||
                       profile == ORCH_WIND_PROFILE_PICCOLO ||
                       profile == ORCH_WIND_PROFILE_CLARINET) ? 2u : 3u;
        } else {
            divisor = (profile == ORCH_BRASS_PROFILE_TRUMPET) ? 2u : 3u;
        }
    }
    samples /= divisor;
    return samples ? samples : 1u;
}

/* Family excitation coefficients are profile data resolved once at NOTE_ON.
 * The sample loop consumes two small bytes; it never switches on instrument ID. */
static uint8_t wind_noise_mix_for(uint8_t profile)
{
    switch ((orch_model_profile_t)profile) {
    case ORCH_WIND_PROFILE_FLUTE: return 7u;
    case ORCH_WIND_PROFILE_PICCOLO: return 9u;
    case ORCH_WIND_PROFILE_OBOE: return 2u;
    case ORCH_WIND_PROFILE_CLARINET: return 3u;
    case ORCH_WIND_PROFILE_BASSOON: return 2u;
    default: return 0u;
    }
}

static uint8_t wind_breath_curve_for(uint8_t profile)
{
    switch ((orch_model_profile_t)profile) {
    case ORCH_WIND_PROFILE_FLUTE: return 1u;
    case ORCH_WIND_PROFILE_PICCOLO: return 2u;
    case ORCH_WIND_PROFILE_OBOE: return 5u;
    case ORCH_WIND_PROFILE_CLARINET: return 4u;
    case ORCH_WIND_PROFILE_BASSOON: return 3u;
    default: return 0u;
    }
}

static uint8_t string_bow_curve_for(uint8_t profile)
{
    switch ((orch_model_profile_t)profile) {
    case ORCH_STRING_PROFILE_VIOLIN: return 6u;
    case ORCH_STRING_PROFILE_VIOLA: return 4u;
    case ORCH_STRING_PROFILE_CELLO: return 3u;
    case ORCH_STRING_PROFILE_CONTRABASS: return 2u;
    default: return 0u;
    }
}

static uint8_t brass_pressure_curve_for(uint8_t profile)
{
    switch ((orch_model_profile_t)profile) {
    case ORCH_BRASS_PROFILE_HORN: return 2u;
    case ORCH_BRASS_PROFILE_TRUMPET: return 4u;
    case ORCH_BRASS_PROFILE_TROMBONE: return 3u;
    case ORCH_BRASS_PROFILE_TUBA: return 1u;
    default: return 0u;
    }
}

static int16_t voice_sample(orch_voice_t *v)
{
    int32_t y;
    if (v->family == ORCH_FAMILY_STRINGS ||
        v->family == ORCH_FAMILY_WOODWINDS ||
        v->family == ORCH_FAMILY_BRASS) {
        uint8_t index = (uint8_t)(v->phase >> 27);
        uint8_t next = (uint8_t)((index + 1u) & 31u);
        int32_t fraction = (int32_t)((v->phase >> 19) & 0xffu);
        const int16_t *table = v->wave_table;
        int32_t a, b;
        a = table[index];
        b = table[next];
        y = a + (((b - a) * fraction) >> 8);
        /* Only notes in the two register-overlap zones pay for a second
         * table scan. Both scans share phase, so this is spectral morphing,
         * not detuning, chorus or an additional oscillator. */
        if (v->wave_table_secondary) {
            const int16_t *second = v->wave_table_secondary;
            int32_t c = second[index];
            int32_t d = second[next];
            int32_t second_y = c + (((d - c) * fraction) >> 8);
            uint16_t mix = v->wave_table_mix;
            y = (y * (255 - mix) + second_y * mix) >> 8;
        }
        if (v->family == ORCH_FAMILY_WOODWINDS) {
            int32_t breath = (int32_t)v->breath;
            /* CC2 drives both level and air/reed excitation. Reed profiles
             * respond more strongly through the middle of the breath range;
             * flute profiles stay closer to a linear air-column response. */
            if (breath && v->wind_breath_curve) {
                breath += (breath * (127 - breath) *
                           (int32_t)v->wind_breath_curve) >> 10;
                if (breath > 127) breath = 127;
            }
            y = mul_q15(y, breath * 258);
            /* Noise colour is instrument-specific and is skipped entirely
             * when breath is closed. No noise work for silent wind voices. */
            if (breath && v->wind_noise_mix) {
                int32_t n;
                v->noise += 0x9e3779b9u;
                n = s_noise_table[(v->noise >> 26) & 63u];
                y += (n * breath * (int32_t)v->wind_noise_mix) >> 12;
            }
        } else if (v->family == ORCH_FAMILY_BRASS) {
            int32_t pressure = (int32_t)v->breath;
            /* A bounded, monotonic pressure curve gives each brass profile
             * a different response without another table or oscillator. */
            if (pressure && v->brass_pressure_curve) {
                pressure += (pressure * (127 - pressure) *
                             (int32_t)v->brass_pressure_curve) >> 10;
                if (pressure > 127) pressure = 127;
            }
            y = mul_q15(y, pressure * 258);
        } else if (v->articulation == ORCH_ARTICULATION_PIZZICATO) {
            /* Pluck strength is set by the note event; CC2 is bow pressure,
             * so it must not continuously reshape a plucked transient. */
            y = mul_q15(y, v->excitation);
            v->excitation = (uint16_t)mul_q15(v->excitation,
                                               v->excitation_decay);
        } else {
            int32_t bow_pressure = (int32_t)v->breath;
            /* CC2 is bow energy for sustained strings. A small profile-specific
             * response curve gives violin more bite, while lower sections stay
             * rounder. Coefficient is cached at NOTE_ON; one bounded integer
             * curve calculation is the only added work, and pizzicato bypasses this path. */
            if (bow_pressure && v->string_bow_curve) {
                bow_pressure += (bow_pressure * (127 - bow_pressure) *
                                 (int32_t)v->string_bow_curve) >> 10;
                if (bow_pressure > 127) bow_pressure = 127;
            }
            y = mul_q15(y, bow_pressure * 258);
        }
        v->phase += v->phase_inc;
        return sat16(y);
    }

    if (v->family == ORCH_FAMILY_PERCUSSION) {
        int32_t modal;
        int32_t noise = 0;
        if (v->wave_table) {
            uint8_t index = (uint8_t)(v->phase >> 27);
            uint8_t next = (uint8_t)((index + 1u) & 31u);
            int32_t fraction = (int32_t)((v->phase >> 19) & 0xffu);
            int32_t a = v->wave_table[index];
            int32_t b = v->wave_table[next];
            modal = a + (((b - a) * fraction) >> 8);
        } else {
            modal = triangle(v->phase) >> 1;
        }
        /* Profile-specific transient colour: blend the shared noise source
         * into the instrument's modal/body source. Coefficient is cached at
         * NOTE_ON; zero-noise profiles skip the generator entirely. */
        if (v->percussion_noise_mix) {
            v->noise += 0x6d2b79f5u;
            noise = s_noise_table[(v->noise >> 26) & 63u];
            y = modal + (((noise - modal) *
                          (int32_t)v->percussion_noise_mix) >> 7);
        } else {
            y = modal;
        }
        /* A separate one-pole excitation tail gives each hit family its own
         * decay without another envelope, oscillator, table or buffer. */
        if (v->excitation_decay != ORCH_EXCITATION_SUSTAIN) {
            y = mul_q15(y, v->excitation);
            v->excitation = (uint16_t)mul_q15(v->excitation,
                                               v->excitation_decay);
        }
        v->phase += v->phase_inc;
        return sat16(y);
    }
    return 0;
}

void orch_engine_init(orch_engine_t *e)
{
    uint8_t i;
    if (!e) return;
    memset(e, 0, sizeof(*e));
    { uint8_t part; for (part = 0u; part < ORCH_MAX_PARTS; ++part)
        e->part_timbre[part] = 64u; }
    e->adsr[ORCH_FAMILY_STRINGS].attack_ms = 35u;
    e->adsr[ORCH_FAMILY_STRINGS].decay_ms = 180u;
    e->adsr[ORCH_FAMILY_STRINGS].sustain = 105u;
    e->adsr[ORCH_FAMILY_STRINGS].release_ms = 260u;
    e->adsr[ORCH_FAMILY_WOODWINDS].attack_ms = 12u;
    e->adsr[ORCH_FAMILY_WOODWINDS].decay_ms = 90u;
    e->adsr[ORCH_FAMILY_WOODWINDS].sustain = 112u;
    e->adsr[ORCH_FAMILY_WOODWINDS].release_ms = 140u;
    e->adsr[ORCH_FAMILY_BRASS].attack_ms = 24u;
    e->adsr[ORCH_FAMILY_BRASS].decay_ms = 120u;
    e->adsr[ORCH_FAMILY_BRASS].sustain = 118u;
    e->adsr[ORCH_FAMILY_BRASS].release_ms = 190u;
    e->adsr[ORCH_FAMILY_PERCUSSION].attack_ms = 1u;
    e->adsr[ORCH_FAMILY_PERCUSSION].decay_ms = 220u;
    e->adsr[ORCH_FAMILY_PERCUSSION].sustain = 0u;
    e->adsr[ORCH_FAMILY_PERCUSSION].release_ms = 35u;
    for (i = 0u; i < ORCH_MAX_PARTS; ++i) {
        e->part_adsr[i] = e->adsr[ORCH_FAMILY_STRINGS];
        e->part_model_profile[i] = ORCH_STRING_PROFILE_VIOLIN;
        e->part_family[i] = ORCH_FAMILY_STRINGS;
        e->part_expression[i] = 127u;
        e->part_breath[i] = 96u;
        e->part_pan[i] = (uint8_t)(16u + (i * 95u) / (ORCH_MAX_PARTS - 1u));
        e->part_section[i] = (uint8_t)(i / 2u);
    }
}

void orch_engine_set_adsr(orch_engine_t *e, orch_family_t family,
                          const orch_adsr_t *adsr)
{
    if (!e || !adsr || family >= ORCH_FAMILY_COUNT) return;
    e->adsr[family] = *adsr;
    if (!e->adsr[family].attack_ms) e->adsr[family].attack_ms = 1u;
    if (!e->adsr[family].decay_ms) e->adsr[family].decay_ms = 1u;
    if (!e->adsr[family].release_ms) e->adsr[family].release_ms = 1u;
}

int orch_engine_set_part_section(orch_engine_t *e, uint8_t part,
                                 uint8_t section)
{
    if (!e || part >= ORCH_MAX_PARTS || section >= ORCH_REVERB_SECTIONS)
        return 0;
    e->part_section[part] = section;
    return 1;
}

uint8_t orch_engine_kit_profile(uint8_t pitch)
{
    switch (pitch) {
    case 35u: case 36u: return ORCH_PERCUSSION_PROFILE_BASS_DRUM;
    case 37u: case 38u: case 40u: return ORCH_PERCUSSION_PROFILE_SNARE;
    case 41u: case 43u: case 45u: case 47u: case 48u: case 50u:
        return ORCH_PERCUSSION_PROFILE_TIMPANI;
    case 49u: case 51u: case 57u: case 59u: return ORCH_PERCUSSION_PROFILE_CYMBAL;
    case 52u: case 55u: return ORCH_PERCUSSION_PROFILE_TAMTAM;
    case 54u: return ORCH_PERCUSSION_PROFILE_TAMBOURINE;
    case 76u: case 77u: return ORCH_PERCUSSION_PROFILE_WOODBLOCK;
    case 80u: case 81u: return ORCH_PERCUSSION_PROFILE_TRIANGLE;
    case 82u: return ORCH_PERCUSSION_PROFILE_GLOCKENSPIEL;
    case 83u: return ORCH_PERCUSSION_PROFILE_XYLOPHONE;
    case 84u: return ORCH_PERCUSSION_PROFILE_MARIMBA;
    case 85u: return ORCH_PERCUSSION_PROFILE_VIBRAPHONE;
    case 86u: return ORCH_PERCUSSION_PROFILE_TUBULAR_BELLS;
    /* GM hi-hat / ride keys used by the built-in percussion tables. */
    case 42u: case 44u: case 46u: return ORCH_PERCUSSION_PROFILE_TAMBOURINE;
    case 39u: return ORCH_PERCUSSION_PROFILE_WOODBLOCK;
    default: return ORCH_MODEL_PROFILE_COUNT;
    }
}

int orch_engine_set_part_kit(orch_engine_t *e, uint8_t part, uint8_t enabled)
{
    if (!e || part >= ORCH_MAX_PARTS) return 0;
    e->part_kit[part] = (uint8_t)(enabled != 0u);
    return 1;
}

void orch_engine_set_part_pan(orch_engine_t *e, uint8_t part, uint8_t pan)
{
    uint8_t i;
    if (!e || part >= ORCH_MAX_PARTS) return;
    e->part_pan[part] = pan > 127u ? 127u : pan;
    for (i = 0u; i < ORCH_MAX_VOICES; ++i)
        if (e->voices[i].active && e->voices[i].part == part)
            e->voices[i].pan = player_pan(e->part_pan[part], e->voices[i].player);
}

int orch_engine_set_part_adsr(orch_engine_t *e, uint8_t part,
                              const orch_adsr_t *adsr)
{
    if (!e || !adsr || part >= ORCH_MAX_PARTS) return 0;
    e->part_adsr[part] = *adsr;
    if (!e->part_adsr[part].attack_ms) e->part_adsr[part].attack_ms = 1u;
    if (!e->part_adsr[part].decay_ms) e->part_adsr[part].decay_ms = 1u;
    if (!e->part_adsr[part].release_ms) e->part_adsr[part].release_ms = 1u;
    if (e->part_adsr[part].sustain > 127u) e->part_adsr[part].sustain = 127u;
    return 1;
}

int orch_engine_get_part_adsr(const orch_engine_t *e, uint8_t part,
                              orch_adsr_t *adsr)
{
    if (!e || !adsr || part >= ORCH_MAX_PARTS) return 0;
    *adsr = e->part_adsr[part];
    return 1;
}

uint8_t orch_engine_get_part_pan(const orch_engine_t *e, uint8_t part)
{
    return (!e || part >= ORCH_MAX_PARTS) ? 0u : e->part_pan[part];
}

uint8_t orch_engine_get_part_control(const orch_engine_t *e, uint8_t part,
                                     uint8_t controller)
{
    if (!e || part >= ORCH_MAX_PARTS) return 0u;
    if (controller == 11u) return e->part_expression[part];
    if (controller == 2u) return e->part_breath[part];
    return 0u;
}

uint8_t orch_engine_get_part_family(const orch_engine_t *e, uint8_t part)
{
    return (!e || part >= ORCH_MAX_PARTS) ? 0xffu : e->part_family[part];
}

uint32_t orch_engine_get_voice_steals(const orch_engine_t *e)
{
    return e ? e->voice_steals : 0u;
}

uint32_t orch_engine_get_rejected_notes(const orch_engine_t *e)
{
    return e ? e->rejected_notes : 0u;
}

/* A score part represents one assigned instrument family. Legacy direct
 * NOTE_ON callers may select a family before the part is sounding, but a
 * family change while that part owns an active voice is rejected. This
 * prevents a new note from silently changing the identity of a live part. */
static uint8_t default_profile_for_family(orch_family_t family)
{
    switch (family) {
    case ORCH_FAMILY_STRINGS: return ORCH_STRING_PROFILE_VIOLIN;
    case ORCH_FAMILY_WOODWINDS: return ORCH_WIND_PROFILE_FLUTE;
    case ORCH_FAMILY_BRASS: return ORCH_BRASS_PROFILE_HORN;
    case ORCH_FAMILY_PERCUSSION: return ORCH_PERCUSSION_PROFILE_TIMPANI;
    default: return ORCH_STRING_PROFILE_VIOLIN;
    }
}

static int part_has_active_voice(const orch_engine_t *e, uint8_t part)
{
    uint8_t i;
    for (i = 0u; i < ORCH_MAX_VOICES; ++i)
        if (e->voices[i].active && e->voices[i].part == part)
            return 1;
    return 0;
}

static int profile_matches_family(uint8_t profile, orch_family_t family)
{
    switch (family) {
    case ORCH_FAMILY_STRINGS:
        return profile <= ORCH_STRING_PROFILE_CONTRABASS;
    case ORCH_FAMILY_WOODWINDS:
        return profile >= ORCH_WIND_PROFILE_FLUTE &&
               profile <= ORCH_WIND_PROFILE_BASSOON;
    case ORCH_FAMILY_BRASS:
        return profile >= ORCH_BRASS_PROFILE_HORN &&
               profile <= ORCH_BRASS_PROFILE_TUBA;
    case ORCH_FAMILY_PERCUSSION:
        return profile >= ORCH_PERCUSSION_PROFILE_TIMPANI &&
               profile <= ORCH_PERCUSSION_PROFILE_HARPSICHORD;
    default:
        return 0;
    }
}

int orch_engine_note_on_articulated(orch_engine_t *e, uint32_t note_id,
                                    uint8_t pitch, uint8_t velocity, uint8_t part,
                                    uint8_t player, orch_family_t family,
                                    orch_articulation_t articulation)
{
    uint8_t i, slot = ORCH_MAX_VOICES, kit_profile = ORCH_MODEL_PROFILE_COUNT;
    uint32_t oldest = 0xffffffffu;
    orch_voice_t *v;
    if (!e || !note_id || pitch > 127u || part >= ORCH_MAX_PARTS ||
        family >= ORCH_FAMILY_COUNT || !velocity) return 0;
    if (e->part_family[part] != (uint8_t)family) {
        if (part_has_active_voice(e, part)) {
            ++e->rejected_notes;
            return 0;
        }
        e->part_family[part] = (uint8_t)family;
        if (!profile_matches_family(e->part_model_profile[part], family))
            e->part_model_profile[part] = default_profile_for_family(family);
        e->part_adsr[part] = e->adsr[family];
    }
    if (family == ORCH_FAMILY_PERCUSSION && e->part_kit[part]) {
        kit_profile = orch_engine_kit_profile(pitch);
        if (kit_profile >= ORCH_MODEL_PROFILE_COUNT) {
            ++e->rejected_notes;
            return 0;
        }
    }
    /* Prefer a free slot. If full, recycle a release-tail voice from
     * the same section first, then any release-tail voice. Never steal
     * a sounding/held note: ensemble parts retain independent ownership. */
    for (i = 0u; i < ORCH_MAX_VOICES; ++i) {
        if (!e->voices[i].active) { slot = i; break; }
    }
    if (slot == ORCH_MAX_VOICES) {
        oldest = 0xffffffffu;
        for (i = 0u; i < ORCH_MAX_VOICES; ++i) {
            const orch_voice_t *candidate = &e->voices[i];
            if (candidate->active && candidate->stage == ORCH_ENV_RELEASE &&
                e->part_section[candidate->part] == e->part_section[part] &&
                candidate->age < oldest) {
                oldest = candidate->age;
                slot = i;
            }
        }
    }
    if (slot == ORCH_MAX_VOICES) {
        oldest = 0xffffffffu;
        for (i = 0u; i < ORCH_MAX_VOICES; ++i) {
            const orch_voice_t *candidate = &e->voices[i];
            if (candidate->active && candidate->stage == ORCH_ENV_RELEASE &&
                candidate->age < oldest) {
                oldest = candidate->age;
                slot = i;
            }
        }
    }
    if (slot == ORCH_MAX_VOICES) {
        e->rejected_notes++;
        return 0;
    }
    if (e->voices[slot].active) e->voice_steals++;
    v = &e->voices[slot];
    memset(v, 0, sizeof(*v));
    v->note_id = note_id;
    v->pitch = pitch;
    v->velocity = velocity;
    v->part = part;
    v->player = player;
    v->family = (uint8_t)family;
    v->model_profile = e->part_model_profile[part];
    if (kit_profile < ORCH_MODEL_PROFILE_COUNT) v->model_profile = kit_profile;
    v->wind_noise_mix = (family == ORCH_FAMILY_WOODWINDS) ?
        wind_noise_mix_for(v->model_profile) : 0u;
    v->wind_breath_curve = (family == ORCH_FAMILY_WOODWINDS) ?
        wind_breath_curve_for(v->model_profile) : 0u;
    v->brass_pressure_curve = (family == ORCH_FAMILY_BRASS) ?
        brass_pressure_curve_for(v->model_profile) : 0u;
    v->string_bow_curve = (family == ORCH_FAMILY_STRINGS) ?
        string_bow_curve_for(v->model_profile) : 0u;
    v->percussion_noise_mix = (family == ORCH_FAMILY_PERCUSSION) ?
        percussion_noise_mix_for(v->model_profile) : 0u;
    v->articulation = (uint8_t)articulation;
    if (family == ORCH_FAMILY_STRINGS) {
        v->wave_table = string_table_for(v->model_profile, v->articulation, pitch);
        v->wave_table_secondary = string_secondary_table_for(
            v->model_profile, v->articulation, pitch, &v->wave_table_mix);
    }
    else if (family == ORCH_FAMILY_WOODWINDS) {
        v->wave_table = wind_table_for(v->model_profile, pitch);
        v->wave_table_secondary = wind_secondary_table_for(
            v->model_profile, pitch, &v->wave_table_mix);
    }
    else if (family == ORCH_FAMILY_BRASS) {
        v->wave_table = brass_table_for(v->model_profile, pitch);
        v->wave_table_secondary = brass_secondary_table_for(
            v->model_profile, pitch, &v->wave_table_mix);
    }
    else if (family == ORCH_FAMILY_PERCUSSION)
        v->wave_table = percussion_table_for(v->model_profile, pitch);
    v->wave_table_base_mix = v->wave_table_mix;
    v->wave_table_mix = timbre_mix_for(v->wave_table_base_mix,
                                        v->model_profile,
                                        e->part_timbre[part]);
    v->excitation = 32767u;
    v->excitation_decay = (family == ORCH_FAMILY_PERCUSSION) ?
        percussion_decay_for(v->model_profile) : 32766u;
    v->phase_inc = s_note_inc[pitch];
    v->noise = 0x9e3779b9u ^ note_id ^ ((uint32_t)pitch << 16);
    v->age = ++e->age_counter;
    v->pan = player_pan(e->part_pan[part], player);
    v->expression = e->part_expression[part];
    v->breath = e->part_breath[part];
    v->env_level = 0u;
    {
        const orch_adsr_t *a = &e->part_adsr[part];
        uint32_t attack_samples = ms_samples(a->attack_ms);
        uint32_t decay_samples = ms_samples(a->decay_ms);
        attack_samples = articulation_attack_samples(
            attack_samples, family, v->model_profile, articulation);
        uint32_t release_samples = ms_samples(a->release_ms);
        uint32_t sustain = (uint32_t)a->sustain * 32767u / 127u;
        v->env_step = (32767u + attack_samples - 1u) / attack_samples;
        v->decay_step = (32767u - sustain + decay_samples - 1u) / decay_samples;
        v->release_samples = release_samples;
        v->sustain_level = sustain;
    }
    if (!v->env_step) v->env_step = 1u;
    v->stage = ORCH_ENV_ATTACK;
    v->active = 1u;
    return 1;
}

int orch_engine_note_on_player(orch_engine_t *e, uint32_t note_id,
                               uint8_t pitch, uint8_t velocity, uint8_t part,
                               uint8_t player, orch_family_t family)
{
    return orch_engine_note_on_articulated(e, note_id, pitch, velocity, part,
                                           player, family,
                                           ORCH_ARTICULATION_LEGATO);
}

int orch_engine_note_on(orch_engine_t *e, uint32_t note_id, uint8_t pitch,
                        uint8_t velocity, uint8_t part, orch_family_t family)
{
    return orch_engine_note_on_player(e, note_id, pitch, velocity, part,
                                      0xffu, family);
}

void orch_engine_note_off(orch_engine_t *e, uint32_t note_id)
{
    uint8_t i;
    if (!e || !note_id) return;
    for (i = 0u; i < ORCH_MAX_VOICES; ++i) {
        orch_voice_t *v = &e->voices[i];
        if (!v->active || v->note_id != note_id) continue;
        /* Percussion is an event-triggered one-shot: MIDI NOTE_OFF must not
         * truncate the mallet/noise decay. Its envelope ends itself at zero. */
        if (v->family != ORCH_FAMILY_PERCUSSION)
            env_begin_release(v);
    }
}

void orch_engine_control_change(orch_engine_t *e, uint8_t part,
                                uint8_t controller, uint8_t value)
{
    uint8_t i;
    if (!e || part >= ORCH_MAX_PARTS) return;
    if (controller == 11u) e->part_expression[part] = value;
    else if (controller == 2u) e->part_breath[part] = value;
    else if (controller == 74u) e->part_timbre[part] = value;
    else return;
    for (i = 0u; i < ORCH_MAX_VOICES; ++i) {
        orch_voice_t *v = &e->voices[i];
        if (v->active && v->part == part) {
            if (controller == 11u) v->expression = value;
            else if (controller == 2u) v->breath = value;
            else {
                v->wave_table_mix = timbre_mix_for(v->wave_table_base_mix,
                                                    v->model_profile, value);
            }
        }
    }
}

void orch_engine_all_notes_off(orch_engine_t *e, uint8_t part)
{
    uint8_t i;
    if (!e) return;
    for (i = 0u; i < ORCH_MAX_VOICES; ++i) {
        orch_voice_t *v = &e->voices[i];
        if (!v->active || (part < ORCH_MAX_PARTS && v->part != part))
            continue;
        /* Match MIDI NOTE_OFF semantics: one-shot percussion tails ring out. */
        if (v->family != ORCH_FAMILY_PERCUSSION)
            env_begin_release(v);
    }
}

static void engine_render_internal(orch_engine_t *e, orch_reverb_t *reverb,
                                   int16_t *out, uint16_t frames)
{
    uint16_t f;
    uint8_t i;
    if (!e || !out) return;
    for (f = 0u; f < frames; ++f) {
        int32_t left = 0, right = 0;
        int32_t section_l[ORCH_REVERB_SECTIONS];
        int32_t section_r[ORCH_REVERB_SECTIONS];
        int16_t send_l[ORCH_REVERB_SECTIONS];
        int16_t send_r[ORCH_REVERB_SECTIONS];
        int16_t wet_l = 0, wet_r = 0;
        /* The dry-only renderer has no section sends. Avoid clearing and
         * accumulating eight section-bus values for every output frame. */
        if (reverb) {
            for (i = 0u; i < ORCH_REVERB_SECTIONS; ++i) {
                section_l[i] = 0;
                section_r[i] = 0;
            }
        }
        for (i = 0u; i < ORCH_MAX_VOICES; ++i) {
            orch_voice_t *v = &e->voices[i];
            int32_t sample, gain, lpan, rpan, l, r;
            uint8_t section;
            if (!v->active) continue;
            sample = voice_sample(v);
            env_tick(v);
            if (!v->active) continue;
            gain = (int32_t)v->env_level;
            gain = mul_q15(gain, (int32_t)v->velocity * 258);
            gain = mul_q15(gain, (int32_t)v->expression * 258);
            sample = mul_q15(sample, gain);
            lpan = (127 - v->pan) * 258;
            rpan = v->pan * 258;
            l = mul_q15(sample, lpan);
            r = mul_q15(sample, rpan);
            left += l;
            right += r;
            if (reverb) {
                section = e->part_section[v->part];
                if (section < ORCH_REVERB_SECTIONS) {
                    section_l[section] += l;
                    section_r[section] += r;
                }
            }
        }
        if (reverb) {
            for (i = 0u; i < ORCH_REVERB_SECTIONS; ++i) {
                send_l[i] = sat16(section_l[i]);
                send_r[i] = sat16(section_r[i]);
            }
            orch_reverb_process_frame(reverb, send_l, send_r, &wet_l, &wet_r);
            left += wet_l;
            right += wet_r;
        }
        out[(uint32_t)f * 2u] = sat16(left);
        out[(uint32_t)f * 2u + 1u] = sat16(right);
    }
}

void orch_engine_render(orch_engine_t *e, int16_t *out, uint16_t frames)
{
    engine_render_internal(e, NULL, out, frames);
}

void orch_engine_render_reverb(orch_engine_t *e, orch_reverb_t *reverb,
                               int16_t *out, uint16_t frames)
{
    engine_render_internal(e, reverb, out, frames);
}

uint8_t orch_engine_active_voices(const orch_engine_t *e)
{
    uint8_t i, n = 0u;
    if (!e) return 0u;
    for (i = 0u; i < ORCH_MAX_VOICES; ++i)
        if (e->voices[i].active) ++n;
    return n;
}
