/* Clean-room English-to-ARPAbet translator & Klatt-style 3-formant speech synthesizer
 * for translator.library, narrator.device, and Workbench Say.
 *
 * Uses constant-peak-gain 2nd-order bandpass resonators (F1/F2/F3 + parallel fricative)
 * in pure Q14 32-bit integer arithmetic (zero libm/math.h, zero 64-bit mul helpers,
 * zero VLAs, zero compiler extensions -> MC68060 Kickstart + host GCC + MSVC clean).
 */
#include "devices/narrator_synth.h"

#ifdef PFS3_FREESTANDING
#include "k68_kernel.h"
#endif

/* Exact Q14 quarter-wave cosine table: round(16384 * cos(2*pi*i/256)), i=0..64 */
static const int16_t g_qcos65[65] = {
     16384,  16379,  16364,  16340,  16305,  16261,  16207,  16143,  16069,  15986,  15893,  15791,  15679,
     15557,  15426,  15286,  15137,  14978,  14811,  14635,  14449,  14256,  14053,  13842,  13623,  13395,
     13160,  12916,  12665,  12406,  12140,  11866,  11585,  11297,  11003,  10702,  10394,  10080,   9760,
      9434,   9102,   8765,   8423,   8076,   7723,   7366,   7005,   6639,   6270,   5897,   5520,   5139,
      4756,   4370,   3981,   3590,   3196,   2801,   2404,   2006,   1606,   1205,    804,    402,      0,
};

static int32_t q14_cos(uint32_t phase256) {
    phase256 &= 255U;
    if (phase256 < 64U)  return (int32_t)g_qcos65[phase256];
    if (phase256 < 128U) return -(int32_t)g_qcos65[128U - phase256];
    if (phase256 < 192U) return -(int32_t)g_qcos65[phase256 - 128U];
    return (int32_t)g_qcos65[256U - phase256];
}

/* Linear-interpolated Q14 cosine for phase in [0..65535] */
static int32_t q14_cos_fp16(uint32_t phase16) {
    phase16 &= 65535U;
    uint32_t idx = phase16 >> 8;
    int32_t frac = (int32_t)(phase16 & 255U);
    int32_t c0 = q14_cos(idx);
    int32_t c1 = q14_cos(idx + 1U);
    return c0 + (((c1 - c0) * frac) >> 8);
}

/* Approximate Q14 exp(-pi * bw / 16000) clamped <= 16252 (r <= 0.992) for guaranteed stability */
static int32_t q14_pole_r(uint32_t bw_hz) {
    /* pi / 16000 * 16384 = 3.217; scale: x = bw * 3217 / 1000 in Q14 units */
    int32_t x = (int32_t)((bw_hz * 3217U) / 1000U);
    if (x < 0) x = 0;
    if (x > 16000) x = 16000;
    /* exp(-x) ~= 1 - x + x^2/2 - x^3/6 in Q14 */
    int32_t x2 = (x * x) >> 14;
    int32_t x3 = (x2 * x) >> 14;
    int32_t r = 16384 - x + (x2 >> 1) - (x3 / 6);
    if (r < 4096) r = 4096;
    if (r > 16252) r = 16252;
    return r;
}

typedef struct res_bp {
    int32_t a, b, c;    /* Q14 coeffs: y = a*(x - x2) + b*y1 + c*y2 */
    int32_t x1, x2;
    int32_t y1, y2;
} res_bp_t;

static void res_bp_set(res_bp_t *rs, uint32_t freq_hz, uint32_t bw_hz) {
    if (freq_hz < 80U) freq_hz = 80U;
    if (freq_hz > 7200U) freq_hz = 7200U;
    if (bw_hz < 45U) bw_hz = 45U;
    if (bw_hz > 2400U) bw_hz = 2400U;
    int32_t r = q14_pole_r(bw_hz);
    int32_t r2 = (r * r) >> 14;
    /* phase16 = freq * 65536 / 16000 = freq * 4096 / 1000 */
    uint32_t p16 = (freq_hz * 4096U) / 1000U;
    int32_t cs = q14_cos_fp16(p16);
    rs->a = (16384 - r2) >> 1;      /* constant-peak-gain bandpass */
    rs->b = (2 * r * cs) >> 14;
    rs->c = -r2;
}

static int32_t res_bp_tick(res_bp_t *rs, int32_t x) {
    if (x > 24000) x = 24000;
    if (x < -24000) x = -24000;
    int32_t dx = x - rs->x2;
    /* Scale terms by >> 2 before summing to keep 32-bit math strictly overflow-free */
    int32_t acc = (rs->a * (dx >> 2)) + (rs->b * (rs->y1 >> 2)) + (rs->c * (rs->y2 >> 2));
    int32_t y = acc >> 12;
    if (y > 32000) y = 32000;
    if (y < -32000) y = -32000;
    rs->x2 = rs->x1;
    rs->x1 = x;
    rs->y2 = rs->y1;
    rs->y1 = y;
    return y;
}

/* ==================== Phoneme Parameter Table (Peterson-Barney / Klatt) ==================== */
typedef struct ph_def {
    char     sym[3];
    uint8_t  dur_ms;
    uint8_t  kind;     /* 0=sil, 1=vowel, 2=sonorant, 3=fricative, 4=stop, 5=affricate */
    uint16_t f1, f2, f3;
    uint16_t b1, b2, b3;
    uint8_t  a1, a2, a3;   /* parallel formant gains 0..255 */
    uint8_t  av, af, ah;   /* voicing, frication, aspiration 0..255 */
    uint16_t ff, fb;       /* fricative/burst center freq & bandwidth */
    uint16_t tf1, tf2, tf3;/* diphthong glide target (0 = steady) */
} ph_def_t;

enum {
    PH_SIL = 0, PH_VOWEL = 1, PH_SONOR = 2, PH_FRIC = 3, PH_STOP = 4, PH_AFFR = 5
};

static const ph_def_t g_ph_tab[] = {
    /* Pause */
    { "PA", 110, PH_SIL,   400, 1400, 2500, 200, 200, 200,   0,   0,   0,   0,   0,   0, 2000, 600,    0,    0,    0 },
    { "SP",  55, PH_SIL,   400, 1400, 2500, 200, 200, 200,   0,   0,   0,   0,   0,   0, 2000, 600,    0,    0,    0 },
    { "CM", 150, PH_SIL,   400, 1400, 2500, 200, 200, 200,   0,   0,   0,   0,   0,   0, 2000, 600,    0,    0,    0 },
    { "PD", 220, PH_SIL,   400, 1400, 2500, 200, 200, 200,   0,   0,   0,   0,   0,   0, 2000, 600,    0,    0,    0 },

    /* Monophthong vowels */
    { "IY", 105, PH_VOWEL, 270, 2290, 3010,  60,  90, 150, 115, 220, 120, 220,   0,   0, 2600, 500,    0,    0,    0 },
    { "IH",  75, PH_VOWEL, 390, 1990, 2550,  65, 100, 150, 140, 195, 100, 215,   0,   0, 2300, 500,    0,    0,    0 },
    { "EH",  85, PH_VOWEL, 530, 1840, 2480,  70, 100, 140, 175, 175,  90, 220,   0,   0, 2100, 500,    0,    0,    0 },
    { "AE", 105, PH_VOWEL, 660, 1720, 2410,  80, 110, 140, 200, 165,  85, 225,   0,   0, 2000, 500,    0,    0,    0 },
    { "AA", 110, PH_VOWEL, 730, 1090, 2440,  85, 100, 140, 225, 170,  65, 230,   0,   0, 1500, 500,    0,    0,    0 },
    { "AO", 105, PH_VOWEL, 570,  840, 2410,  75,  90, 140, 220, 140,  55, 225,   0,   0, 1200, 450,    0,    0,    0 },
    { "UH",  75, PH_VOWEL, 440, 1020, 2240,  70,  95, 140, 195, 130,  55, 210,   0,   0, 1200, 450,    0,    0,    0 },
    { "UW", 105, PH_VOWEL, 300,  870, 2240,  65,  85, 130, 230, 120,  30, 220,   0,   0, 1000, 400,    0,    0,    0 },
    { "AH",  75, PH_VOWEL, 620, 1220, 2400,  85, 110, 150, 200, 155,  60, 205,   0,   0, 1500, 500,    0,    0,    0 },
    { "ER", 110, PH_VOWEL, 490, 1350, 1690,  75, 100, 120, 175, 150, 130, 210,   0,   0, 1700, 450,    0,    0,    0 },

    /* Diphthongs (glide smoothly from f1..f3 to tf1..tf3) */
    { "EY", 120, PH_VOWEL, 530, 1840, 2480,  70, 100, 140, 175, 195, 105, 225,   0,   0, 2200, 500,  360, 2180, 2750 },
    { "AY", 130, PH_VOWEL, 710, 1120, 2440,  80, 100, 140, 210, 175,  90, 225,   0,   0, 1900, 500,  370, 2120, 2700 },
    { "OY", 130, PH_VOWEL, 570,  860, 2410,  75,  95, 140, 205, 155,  80, 225,   0,   0, 1800, 500,  380, 2050, 2650 },
    { "AW", 125, PH_VOWEL, 690, 1160, 2440,  80, 100, 140, 215, 155,  60, 225,   0,   0, 1400, 500,  360,  890, 2260 },
    { "OW", 120, PH_VOWEL, 540,  960, 2400,  75,  95, 140, 215, 145,  55, 225,   0,   0, 1200, 450,  340,  820, 2240 },

    /* Nasals & glides / liquids */
    { "M",   70, PH_SONOR, 280, 1100, 2200,  65, 160, 220, 180,  45,  25, 155,   0,   0, 1100, 500,    0,    0,    0 },
    { "N",   65, PH_SONOR, 280, 1550, 2500,  65, 150, 220, 175,  55,  30, 155,   0,   0, 1500, 500,    0,    0,    0 },
    { "NG",  75, PH_SONOR, 290, 1200, 2450,  70, 160, 220, 170,  45,  25, 145,   0,   0, 1200, 500,    0,    0,    0 },
    { "L",   65, PH_SONOR, 380, 1050, 2600,  70, 110, 170, 175, 110,  55, 175,   0,   0, 1400, 450,    0,    0,    0 },
    { "R",   70, PH_SONOR, 420, 1300, 1620,  75, 105, 120, 165, 140, 145, 180,   0,   0, 1600, 450,    0,    0,    0 },
    { "W",   65, PH_SONOR, 300,  680, 2250,  65,  90, 140, 195,  95,  25, 185,   0,   0,  900, 400,    0,    0,    0 },
    { "Y",   65, PH_SONOR, 280, 2150, 2950,  65,  95, 150, 120, 195, 110, 185,   0,   0, 2400, 450,    0,    0,    0 },

    /* Fricatives & aspirate */
    { "S",   95, PH_FRIC,  400, 1600, 2600, 120, 140, 180,   0,   0,   0,   0, 165,   0, 5200, 1200,   0,    0,    0 },
    { "Z",   85, PH_FRIC,  320, 1600, 2600,  90, 130, 180,  70,  40,  20, 120, 135,   0, 5000, 1200,   0,    0,    0 },
    { "SH", 100, PH_FRIC,  400, 1800, 2500, 120, 140, 180,   0,   0,   0,   0, 175,   0, 2850,  900,   0,    0,    0 },
    { "ZH",  85, PH_FRIC,  320, 1800, 2500,  90, 130, 180,  70,  40,  20, 125, 140,   0, 2800,  900,   0,    0,    0 },
    { "F",   85, PH_FRIC,  400, 1400, 2400, 120, 140, 180,   0,   0,   0,   0, 110,   0, 3900, 1600,   0,    0,    0 },
    { "V",   75, PH_FRIC,  310, 1400, 2400,  90, 130, 180,  80,  40,  20, 130,  80,   0, 3600, 1500,   0,    0,    0 },
    { "TH",  80, PH_FRIC,  400, 1500, 2500, 120, 140, 180,   0,   0,   0,   0, 105,   0, 4200, 1500,   0,    0,    0 },
    { "DH",  65, PH_FRIC,  320, 1500, 2500,  90, 130, 180,  80,  45,  20, 135,  70,   0, 3800, 1400,   0,    0,    0 },
    { "HH",  65, PH_FRIC,  500, 1500, 2500, 120, 140, 180,  90,  70,  40,   0,   0, 125, 1500, 1000,   0,    0,    0 },

    /* Stops (closure + release burst + optional aspiration) */
    { "P",   75, PH_STOP,  320, 1000, 2200, 100, 120, 160,  60,  40,  20,   0, 125,  90, 1100,  800,   0,    0,    0 },
    { "T",   72, PH_STOP,  320, 1750, 2650, 100, 120, 160,  60,  40,  20,   0, 145,  95, 3600, 1100,   0,    0,    0 },
    { "K",   78, PH_STOP,  340, 1450, 2400, 100, 120, 160,  60,  40,  20,   0, 140,  95, 2100,  900,   0,    0,    0 },
    { "B",   65, PH_STOP,  260, 1050, 2250,  80, 110, 160, 110,  40,  20, 100,  90,   0, 1000,  750,   0,    0,    0 },
    { "D",   62, PH_STOP,  260, 1750, 2600,  80, 110, 160, 110,  40,  20, 105, 105,   0, 3200, 1000,   0,    0,    0 },
    { "G",   66, PH_STOP,  270, 1450, 2350,  80, 110, 160, 110,  40,  20, 100, 105,   0, 1900,  850,   0,    0,    0 },

    /* Affricates */
    { "CH", 105, PH_AFFR,  380, 1750, 2550, 110, 130, 170,   0,   0,   0,   0, 170,  40, 3000, 1000,   0,    0,    0 },
    { "JH",  95, PH_AFFR,  300, 1750, 2550,  90, 120, 170,  80,  40,  20, 110, 145,   0, 2850, 1000,   0,    0,    0 },
};

#define PH_TAB_LEN (sizeof(g_ph_tab) / sizeof(g_ph_tab[0]))

static const ph_def_t *find_ph(const char *sym) {
    for (size_t i = 0; i < PH_TAB_LEN; i++) {
        if (g_ph_tab[i].sym[0] == sym[0] && g_ph_tab[i].sym[1] == sym[1]) {
            return &g_ph_tab[i];
        }
    }
    return &g_ph_tab[1]; /* SP */
}

/* ==================== English-to-ARPAbet Translator ==================== */
static void emit_str(char *out, LONG outlen, LONG *o, const char *s) {
    if (!s) return;
    while (*s && *o + 2 < outlen) {
        out[(*o)++] = *s++;
    }
}

static void emit_ph(char *out, LONG outlen, LONG *o, const char *ph) {
    if (*o > 0 && out[*o - 1] != ' ' && *o + 4 < outlen) out[(*o)++] = ' ';
    emit_str(out, outlen, o, ph);
}

static char to_lower_ch(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static BOOL is_alpha_ch(char c) {
    c = to_lower_ch(c);
    return (c >= 'a' && c <= 'z') ? TRUE : FALSE;
}

static BOOL is_vowel_ch(char c) {
    c = to_lower_ch(c);
    return (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u') ? TRUE : FALSE;
}

static BOOL word_eq(const char *w, int wlen, const char *lit) {
    int i = 0;
    while (i < wlen && lit[i]) {
        if (to_lower_ch(w[i]) != lit[i]) return FALSE;
        i++;
    }
    return (i == wlen && lit[i] == '\0') ? TRUE : FALSE;
}

typedef struct dict_ent {
    const char *word;
    const char *ph;
} dict_ent_t;

static const dict_ent_t g_dict[] = {
    { "the",       "DH AH" },
    { "a",         "AH" },
    { "of",        "AH V" },
    { "to",        "T UW" },
    { "you",       "Y UW" },
    { "your",      "Y AO R" },
    { "are",       "AA R" },
    { "is",        "IH Z" },
    { "was",       "W AA Z" },
    { "were",      "W ER" },
    { "have",      "HH AE V" },
    { "been",      "B IH N" },
    { "from",      "F R AH M" },
    { "with",      "W IH DH" },
    { "this",      "DH IH S" },
    { "that",      "DH AE T" },
    { "what",      "W AH T" },
    { "where",     "W EH R" },
    { "when",      "W EH N" },
    { "who",       "HH UW" },
    { "why",       "W AY" },
    { "how",       "HH AW" },
    { "will",      "W IH L" },
    { "would",     "W UH D" },
    { "could",     "K UH D" },
    { "should",    "SH UH D" },
    { "yes",       "Y EH S" },
    { "no",        "N OW" },
    { "okay",      "OW K EY" },
    { "ok",        "OW K EY" },
    { "please",    "P L IY Z" },
    { "hello",     "HH AH L OW" },
    { "world",     "W ER L D" },
    { "welcome",   "W EH L K AH M" },
    { "amiga",     "AH M IY G AH" },
    { "amigaos",   "AH M IY G AH OW EH S" },
    { "workbench", "W ER K B EH N CH" },
    { "kickstart", "K IH K S T AA R T" },
    { "system",    "S IH S T AH M" },
    { "ready",     "R EH D IY" },
    { "speech",    "S P IY CH" },
    { "voice",     "V OY S" },
    { "audio",     "AO D IY OW" },
    { "sound",     "S AW N D" },
    { "narrator",  "N AE R EY T ER" },
    { "say",       "S EY" },
    { "window",    "W IH N D OW" },
    { "mouse",     "M AW S" },
    { "disk",      "D IH S K" },
    { "drive",     "D R AY V" },
    { "file",      "F AY L" },
    { "open",      "OW P AH N" },
    { "close",     "K L OW Z" },
    { "test",      "T EH S T" },
    { "computer",  "K AH M P Y UW T ER" },
    { "keyboard",  "K IY B AO R D" },
    { "screen",    "S K R IY N" },
    { "memory",    "M EH M ER IY" },
    { "version",   "V ER ZH AH N" },
    { "error",     "EH R ER" },
    { "warning",   "W AO R N IH NG" },
    { "complete",  "K AH M P L IY T" },
    { "done",      "D AH N" },
    { "point",     "P OY N T" },
    { "zero",      "Z IH R OW" },
    { "one",       "W AH N" },
    { "two",       "T UW" },
    { "three",     "TH R IY" },
    { "four",      "F AO R" },
    { "five",      "F AY V" },
    { "six",       "S IH K S" },
    { "seven",     "S EH V AH N" },
    { "eight",     "EY T" },
    { "nine",      "N AY N" },
    { "reaction",  "R IY AE K SH AH N" },
    { "demo",      "D EH M OW" },
    { "scroll",    "S K R OW L" },
    { "bar",       "B AA R" },
};

static const char *const g_digit_ph[10] = {
    "Z IH R OW", "W AH N", "T UW", "TH R IY", "F AO R",
    "F AY V", "S IH K S", "S EH V AH N", "EY T", "N AY N"
};

static BOOL match_seq(const char *w, int pos, int wlen, const char *seq) {
    int i = 0;
    while (seq[i]) {
        if (pos + i >= wlen || to_lower_ch(w[pos + i]) != seq[i]) return FALSE;
        i++;
    }
    return TRUE;
}

static void translate_word(const char *w, int wlen, char *out, LONG outlen, LONG *o) {
    for (size_t i = 0; i < sizeof(g_dict) / sizeof(g_dict[0]); i++) {
        if (word_eq(w, wlen, g_dict[i].word)) {
            emit_ph(out, outlen, o, g_dict[i].ph);
            return;
        }
    }
    /* Silent final 'e' detection for CVCe magic-e lengthening */
    BOOL silent_e = (wlen >= 3 && to_lower_ch(w[wlen - 1]) == 'e' &&
                     !is_vowel_ch(w[wlen - 2]) && is_vowel_ch(w[wlen - 3]));

    int i = 0;
    while (i < wlen && *o + 6 < outlen) {
        char c = to_lower_ch(w[i]);
        char nx = (i + 1 < wlen) ? to_lower_ch(w[i + 1]) : '\0';

        /* Multi-letter rules */
        if (match_seq(w, i, wlen, "tion"))  { emit_ph(out, outlen, o, "SH AH N"); i += 4; continue; }
        if (match_seq(w, i, wlen, "sion"))  { emit_ph(out, outlen, o, "ZH AH N"); i += 4; continue; }
        if (match_seq(w, i, wlen, "ought")) { emit_ph(out, outlen, o, "AO T");    i += 5; continue; }
        if (match_seq(w, i, wlen, "ould"))  { emit_ph(out, outlen, o, "UH D");    i += 4; continue; }
        if (match_seq(w, i, wlen, "igh"))   { emit_ph(out, outlen, o, "AY");      i += 3; continue; }
        if (match_seq(w, i, wlen, "tch"))   { emit_ph(out, outlen, o, "CH");      i += 3; continue; }
        if (match_seq(w, i, wlen, "dge"))   { emit_ph(out, outlen, o, "JH");      i += 3; continue; }
        if (match_seq(w, i, wlen, "ph"))    { emit_ph(out, outlen, o, "F");       i += 2; continue; }
        if (match_seq(w, i, wlen, "sh"))    { emit_ph(out, outlen, o, "SH");      i += 2; continue; }
        if (match_seq(w, i, wlen, "ch"))    { emit_ph(out, outlen, o, "CH");      i += 2; continue; }
        if (match_seq(w, i, wlen, "th"))    { emit_ph(out, outlen, o, (i == 0 && wlen <= 4) ? "DH" : "TH"); i += 2; continue; }
        if (match_seq(w, i, wlen, "wh"))    { emit_ph(out, outlen, o, "W");       i += 2; continue; }
        if (match_seq(w, i, wlen, "ng"))    { emit_ph(out, outlen, o, "NG");      i += 2; continue; }
        if (match_seq(w, i, wlen, "ck"))    { emit_ph(out, outlen, o, "K");       i += 2; continue; }
        if (match_seq(w, i, wlen, "qu"))    { emit_ph(out, outlen, o, "K W");     i += 2; continue; }
        if (match_seq(w, i, wlen, "ee"))    { emit_ph(out, outlen, o, "IY");      i += 2; continue; }
        if (match_seq(w, i, wlen, "ea"))    { emit_ph(out, outlen, o, "IY");      i += 2; continue; }
        if (match_seq(w, i, wlen, "oo"))    { emit_ph(out, outlen, o, "UW");      i += 2; continue; }
        if (match_seq(w, i, wlen, "ou"))    { emit_ph(out, outlen, o, "AW");      i += 2; continue; }
        if (match_seq(w, i, wlen, "ow"))    { emit_ph(out, outlen, o, (i + 2 == wlen) ? "OW" : "AW"); i += 2; continue; }
        if (match_seq(w, i, wlen, "oi") || match_seq(w, i, wlen, "oy")) { emit_ph(out, outlen, o, "OY"); i += 2; continue; }
        if (match_seq(w, i, wlen, "ai") || match_seq(w, i, wlen, "ay")) { emit_ph(out, outlen, o, "EY"); i += 2; continue; }
        if (match_seq(w, i, wlen, "au") || match_seq(w, i, wlen, "aw")) { emit_ph(out, outlen, o, "AO"); i += 2; continue; }
        if (match_seq(w, i, wlen, "oa"))    { emit_ph(out, outlen, o, "OW");      i += 2; continue; }
        if (match_seq(w, i, wlen, "ie"))    { emit_ph(out, outlen, o, "IY");      i += 2; continue; }
        if (match_seq(w, i, wlen, "ar"))    { emit_ph(out, outlen, o, "AA R");    i += 2; continue; }
        if (match_seq(w, i, wlen, "er") || match_seq(w, i, wlen, "ir") || match_seq(w, i, wlen, "ur")) {
            emit_ph(out, outlen, o, "ER"); i += 2; continue;
        }
        if (match_seq(w, i, wlen, "or"))    { emit_ph(out, outlen, o, "AO R");    i += 2; continue; }

        /* Skip silent final 'e' */
        if (silent_e && i == wlen - 1) break;
        /* Collapse double consonants */
        if (!is_vowel_ch(c) && c == nx) { i++; continue; }

        BOOL magic = (silent_e && i == wlen - 3);
        switch (c) {
            case 'a': emit_ph(out, outlen, o, magic ? "EY" : (i == wlen - 1 ? "AH" : "AE")); break;
            case 'e': emit_ph(out, outlen, o, magic ? "IY" : (i == wlen - 1 && wlen > 2 ? "IY" : "EH")); break;
            case 'i': emit_ph(out, outlen, o, magic ? "AY" : "IH"); break;
            case 'o': emit_ph(out, outlen, o, magic ? "OW" : "AA"); break;
            case 'u': emit_ph(out, outlen, o, magic ? "UW" : "AH"); break;
            case 'y': emit_ph(out, outlen, o, (i == 0) ? "Y" : (wlen <= 3 ? "AY" : "IY")); break;
            case 'b': emit_ph(out, outlen, o, "B"); break;
            case 'c': emit_ph(out, outlen, o, (nx == 'e' || nx == 'i' || nx == 'y') ? "S" : "K"); break;
            case 'd': emit_ph(out, outlen, o, "D"); break;
            case 'f': emit_ph(out, outlen, o, "F"); break;
            case 'g': emit_ph(out, outlen, o, (nx == 'e' || nx == 'i' || nx == 'y') ? "JH" : "G"); break;
            case 'h': emit_ph(out, outlen, o, "HH"); break;
            case 'j': emit_ph(out, outlen, o, "JH"); break;
            case 'k': emit_ph(out, outlen, o, "K"); break;
            case 'l': emit_ph(out, outlen, o, "L"); break;
            case 'm': emit_ph(out, outlen, o, "M"); break;
            case 'n': emit_ph(out, outlen, o, "N"); break;
            case 'p': emit_ph(out, outlen, o, "P"); break;
            case 'q': emit_ph(out, outlen, o, "K"); break;
            case 'r': emit_ph(out, outlen, o, "R"); break;
            case 's': emit_ph(out, outlen, o, "S"); break;
            case 't': emit_ph(out, outlen, o, "T"); break;
            case 'v': emit_ph(out, outlen, o, "V"); break;
            case 'w': emit_ph(out, outlen, o, "W"); break;
            case 'x': emit_ph(out, outlen, o, "K S"); break;
            case 'z': emit_ph(out, outlen, o, "Z"); break;
            default: break;
        }
        i++;
    }
}

LONG narrator_translate_english(const char *in, LONG inlen, char *out, LONG outlen) {
    if (!in || !out || outlen <= 2) return -1;
    if (inlen <= 0) inlen = (LONG)wb_strlen(in);
    LONG o = 0;
    LONG i = 0;
    while (i < inlen && o + 4 < outlen) {
        char c = in[i];
        if (is_alpha_ch(c)) {
            LONG start = i;
            while (i < inlen && is_alpha_ch(in[i])) i++;
            translate_word(in + start, (int)(i - start), out, outlen, &o);
        } else if (c >= '0' && c <= '9') {
            emit_ph(out, outlen, &o, g_digit_ph[c - '0']);
            i++;
        } else if (c == '.' && i > 0 && i + 1 < inlen &&
                   in[i - 1] >= '0' && in[i - 1] <= '9' &&
                   in[i + 1] >= '0' && in[i + 1] <= '9') {
            emit_str(out, outlen, &o, "  P OY N T  ");
            i++;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (o > 0 && out[o - 1] != ' ' && out[o - 1] != ',' && out[o - 1] != '.' && out[o - 1] != '?') {
                emit_str(out, outlen, &o, "  ");
            }
            i++;
        } else if (c == ',' || c == ';' || c == ':') {
            emit_str(out, outlen, &o, ",  ");
            i++;
        } else if (c == '.') {
            emit_str(out, outlen, &o, ".  ");
            i++;
        } else if (c == '?') {
            emit_str(out, outlen, &o, "?  ");
            i++;
        } else if (c == '!') {
            emit_str(out, outlen, &o, ".  ");
            i++;
        } else {
            i++;
        }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = '\0';
    return 0;
}

/* ==================== Klatt-Style Formant Synthesizer (16 kHz Q14) ==================== */
#define MAX_PH_SEQ 192

typedef struct ph_ev {
    const ph_def_t *def;
    uint32_t dur_samp;
    uint8_t  pitch_mod; /* 0=normal, 1=question rise */
} ph_ev_t;

static int parse_ph_seq(const char *s, int speed_pct, ph_ev_t *seq, int max_seq, BOOL *is_question) {
    int n = 0;
    BOOL q = FALSE;
    const char *p = s;
    while (p && *p && n < max_seq) {
        int spaces = 0;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            spaces++;
            p++;
        }
        /* Insert natural word boundary pause only on 2+ spaces (single space separates phonemes) */
        if (spaces >= 2 && n > 0 && seq[n - 1].def->kind != PH_SIL && n < max_seq) {
            seq[n].def = &g_ph_tab[1]; /* SP */
            seq[n].dur_samp = (uint32_t)((40U * 16U * 100U) / (uint32_t)speed_pct);
            seq[n].pitch_mod = 0;
            n++;
        }
        if (!*p || n >= max_seq) break;
        const ph_def_t *def = NULL;
        if (*p == ',') {
            def = &g_ph_tab[2]; p++;
        } else if (*p == '.' || *p == '!') {
            def = &g_ph_tab[3]; p++;
        } else if (*p == '?') {
            def = &g_ph_tab[3]; q = TRUE; p++;
        } else if (is_alpha_ch(*p)) {
            char a = (char)(to_lower_ch(p[0]) - 32);
            char b = (p[1] && is_alpha_ch(p[1])) ? (char)(to_lower_ch(p[1]) - 32) : '\0';
            char try2[3] = { a, b, '\0' };
            char try1[3] = { a, '\0', '\0' };
            def = NULL;
            if (b) {
                for (size_t i = 0; i < PH_TAB_LEN; i++) {
                    if (g_ph_tab[i].sym[0] == try2[0] && g_ph_tab[i].sym[1] == try2[1]) {
                        def = &g_ph_tab[i]; p += 2; break;
                    }
                }
            }
            if (!def) {
                for (size_t i = 0; i < PH_TAB_LEN; i++) {
                    if (g_ph_tab[i].sym[0] == try1[0] && g_ph_tab[i].sym[1] == '\0') {
                        def = &g_ph_tab[i]; p += 1; break;
                    }
                }
            }
            if (!def) { p++; continue; }
        } else {
            p++; continue;
        }
        uint32_t dur = ((uint32_t)def->dur_ms * 16U * 100U) / (uint32_t)speed_pct;
        if (dur < 160U) dur = 160U;
        seq[n].def = def;
        seq[n].dur_samp = dur;
        seq[n].pitch_mod = q ? 1U : 0U;
        n++;
    }
    if (is_question) *is_question = q;
    return n;
}

static int32_t lerp_i32(int32_t a, int32_t b, uint32_t num, uint32_t den) {
    if (den == 0U) return b;
    if (num >= den) return b;
    return a + (int32_t)(((b - a) * (int32_t)num) / (int32_t)den);
}

/* Warm Klatt glottal closure impulse: sharp closure excites F1/F2/F3 clearly,
 * followed by a gentle 1-pole warmth filter in narrator_synth_phonemes. */
static int32_t glottal_closure_impulse(uint32_t prev_ph, uint32_t cur_ph, BOOL *had_wrap) {
    if (cur_ph < prev_ph) {
        if (had_wrap) *had_wrap = TRUE;
        return 22000;
    }
    if (had_wrap) *had_wrap = FALSE;
    return 0;
}

static int32_t soft_clip16(int32_t s) {
    if (s > 24000) {
        int32_t e = s - 24000;
        s = 24000 + (e * 8000) / (e + 16000);
    } else if (s < -24000) {
        int32_t e = -s - 24000;
        s = -(24000 + (e * 8000) / (e + 16000));
    }
    if (s > 32767) s = 32767;
    if (s < -32768) s = -32768;
    return s;
}

ULONG narrator_synth_phonemes(const char *phonemes, int pitch_pct, int speed_pct,
                              BOOL female, int16_t *pcm_out, ULONG max_samples) {
    if (!phonemes || !phonemes[0] || !pcm_out || max_samples == 0U) return 0U;
    if (pitch_pct < 50) pitch_pct = 50;
    if (pitch_pct > 200) pitch_pct = 200;
    if (speed_pct < 50) speed_pct = 50;
    if (speed_pct > 200) speed_pct = 200;

    ph_ev_t *seq = (ph_ev_t *)wb_zalloc(sizeof(ph_ev_t) * MAX_PH_SEQ);
    if (!seq) return 0U;
    BOOL is_question = FALSE;
    int nph = parse_ph_seq(phonemes, speed_pct, seq, MAX_PH_SEQ, &is_question);
    if (nph <= 0) { wb_free(seq); return 0U; }

    uint32_t total_samp = 0U;
    for (int i = 0; i < nph; i++) total_samp += seq[i].dur_samp;
    if (total_samp == 0U) { wb_free(seq); return 0U; }

    uint32_t base_f0 = (uint32_t)(((female ? 205U : 118U) * (uint32_t)pitch_pct) / 100U);
    if (base_f0 < 60U) base_f0 = 60U;
    if (base_f0 > 400U) base_f0 = 400U;

    res_bp_t r1, r2, r3, rf;
    wb_memset(&r1, 0, sizeof(r1));
    wb_memset(&r2, 0, sizeof(r2));
    wb_memset(&r3, 0, sizeof(r3));
    wb_memset(&rf, 0, sizeof(rf));

    uint32_t glot_ph = 0U;
    int32_t glot_lp = 0;
    uint32_t lfsr = 0xACE13579U;
    ULONG out_idx = 0U;
    uint32_t g_pos = 0U;

    for (int idx = 0; idx < nph && out_idx < max_samples; idx++) {
        const ph_def_t *cur = seq[idx].def;
        const ph_def_t *nxt = (idx + 1 < nph) ? seq[idx + 1].def : &g_ph_tab[0];
        uint32_t dur = seq[idx].dur_samp;
        uint32_t trans_len = dur / 3U;
        if (trans_len > 480U) trans_len = 480U; /* max 30 ms coarticulation */

        for (uint32_t pos = 0U; pos < dur && out_idx < max_samples; pos += 80U, g_pos += 80U) {
            uint32_t blk = dur - pos;
            if (blk > 80U) blk = 80U;
            if (out_idx + blk > max_samples) blk = (uint32_t)(max_samples - out_idx);

            /* Target frequencies (diphthong glide inside phoneme) */
            int32_t cf1 = (int32_t)cur->f1, cf2 = (int32_t)cur->f2, cf3 = (int32_t)cur->f3;
            if (cur->tf1 != 0U) {
                uint32_t gstart = dur / 4U;
                if (pos > gstart && dur > gstart) {
                    cf1 = lerp_i32((int32_t)cur->f1, (int32_t)cur->tf1, pos - gstart, dur - gstart);
                    cf2 = lerp_i32((int32_t)cur->f2, (int32_t)cur->tf2, pos - gstart, dur - gstart);
                    cf3 = lerp_i32((int32_t)cur->f3, (int32_t)cur->tf3, pos - gstart, dur - gstart);
                }
            }

            /* Coarticulate toward next phoneme across last 30 ms (vowels/sonorants) */
            if ((cur->kind == PH_VOWEL || cur->kind == PH_SONOR) &&
                (nxt->kind == PH_VOWEL || nxt->kind == PH_SONOR || nxt->kind == PH_STOP) &&
                trans_len > 0U && pos + trans_len > dur) {
                uint32_t tnum = (pos + trans_len) - dur;
                cf1 = lerp_i32(cf1, (int32_t)nxt->f1, tnum, trans_len);
                cf2 = lerp_i32(cf2, (int32_t)nxt->f2, tnum, trans_len);
                cf3 = lerp_i32(cf3, (int32_t)nxt->f3, tnum, trans_len);
            }

            /* Female vocal tract scaling (~+17% higher formants) */
            if (female && cur->kind != PH_FRIC) {
                cf1 = (cf1 * 116) / 100;
                cf2 = (cf2 * 118) / 100;
                cf3 = (cf3 * 115) / 100;
            }

            res_bp_set(&r1, (uint32_t)cf1, cur->b1);
            res_bp_set(&r2, (uint32_t)cf2, cur->b2);
            res_bp_set(&r3, (uint32_t)cf3, cur->b3);
            res_bp_set(&rf, cur->ff, cur->fb);

            /* Smooth phrase-level F0 intonation contour (declination + question rise) */
            int32_t prog = (int32_t)((g_pos * 100U) / (total_samp ? total_samp : 1U));
            int32_t f0 = (int32_t)base_f0 + ((int32_t)base_f0 * (12 - (prog * 22) / 100)) / 100;
            if (is_question && prog > 70) {
                f0 += ((int32_t)base_f0 * (prog - 70)) / 100;
            }
            if (f0 < 55) f0 = 55;
            if (f0 > 440) f0 = 440;
            uint32_t glot_inc = ((uint32_t)f0 * 4096U) / 1000U; /* *65536/16000 */

            /* Determine block AV / AF / AH gains (stops use closure + release burst + aspiration) */
            int32_t av = (int32_t)cur->av;
            int32_t af = (int32_t)cur->af;
            int32_t ah = (int32_t)cur->ah;
            if (cur->kind == PH_STOP) {
                uint32_t closure = (dur * 55U) / 100U;
                uint32_t burst   = closure + 192U; /* 12 ms crisp burst */
                if (pos < closure) {
                    av = (cur->av > 0) ? (av / 3) : 0; /* voice bar for B/D/G */
                    af = 0; ah = 0;
                } else if (pos < burst) {
                    av = cur->av / 2;
                    /* strong release burst */
                } else {
                    av = cur->av;
                    af = 0; /* aspiration tail for P/T/K */
                }
            } else if (cur->kind == PH_AFFR) {
                uint32_t closure = (dur * 32U) / 100U;
                if (pos < closure) { av = cur->av / 3; af = 0; ah = 0; }
            } else if (cur->kind == PH_SIL) {
                av = 0; af = 0; ah = 0;
            }

            /* 7.5 ms frame fade envelope on edges of each phoneme to avoid clicks */
            for (uint32_t i = 0U; i < blk; i++) {
                uint32_t sp = pos + i;
                int32_t env = 256;
                if (sp < 120U) env = (int32_t)(sp * 256U / 120U);
                else if (sp + 120U > dur) env = (int32_t)((dur - sp) * 256U / 120U);
                if (env < 0) env = 0;

                /* LFSR white noise for frication & aspiration */
                uint32_t bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1U;
                lfsr = (lfsr >> 1) | (bit << 31);
                int32_t noise = ((int32_t)(lfsr & 0x7FFFU) - 16384) >> 2;

                uint32_t next_ph = (glot_ph + glot_inc) & 65535U;
                int32_t imp = glottal_closure_impulse(glot_ph, next_ph, NULL);
                glot_ph = next_ph;
                /* 1-pole warmth filter (~-3dB/oct tilt so formants F1/F2/F3 stay natural & clear) */
                glot_lp = (imp * 5 + glot_lp * 3) >> 3;
                int32_t gd = (av > 0) ? ((glot_lp * av) >> 8) : 0;

                int32_t asp = (ah > 0) ? ((noise * ah) >> 9) : 0;
                int32_t src_v = gd + asp;
                int32_t y1 = (res_bp_tick(&r1, src_v) * (int32_t)cur->a1) >> 8;
                int32_t y2 = (res_bp_tick(&r2, src_v) * (int32_t)cur->a2) >> 8;
                int32_t y3 = (res_bp_tick(&r3, src_v) * (int32_t)cur->a3) >> 8;
                int32_t voiced = y1 + y2 + y3;

                int32_t fric = 0;
                if (af > 0) {
                    int32_t fn = (noise * af) >> 8;
                    fric = res_bp_tick(&rf, fn);
                }

                int32_t out_s = ((voiced * 14 + fric * 2) * env) >> 8;
                pcm_out[out_idx++] = (int16_t)soft_clip16(out_s);
            }
        }
    }

    wb_free(seq);
    return out_idx;
}

ULONG narrator_synth_text(const char *text, int pitch_pct, int speed_pct,
                          BOOL female, int16_t *pcm_out, ULONG max_samples) {
    char ph[768];
    wb_memset(ph, 0, sizeof(ph));
    if (narrator_translate_english(text, 0, ph, (LONG)sizeof(ph)) != 0 || !ph[0]) {
        return 0U;
    }
    return narrator_synth_phonemes(ph, pitch_pct, speed_pct, female, pcm_out, max_samples);
}

void narrator_play_pcm16(const int16_t *pcm, ULONG count, ULONG rate) {
#ifdef PFS3_FREESTANDING
    if (!pcm || count == 0U) return;
    if (rate < 4000U || rate > 48000U) rate = NARRATOR_SAMPLE_RATE;
    ULONG bytes = count * 2U;
    /* Explicitly serialize to little-endian S16LE so big-endian MC68060 matches HDA DMA */
    UBYTE *le = (UBYTE *)wb_malloc(bytes);
    if (!le) return;
    for (ULONG i = 0U; i < count; i++) {
        uint16_t u = (uint16_t)pcm[i];
        le[i * 2U]      = (UBYTE)(u & 0xFFU);
        le[i * 2U + 1U] = (UBYTE)((u >> 8) & 0xFFU);
    }
    pv_w32(KPV_AUD_BASE + 0x04, rate);
    pv_w32(KPV_AUD_BASE + 0x08, (1U << 8) | 16U); /* 1 ch, 16-bit LE */
    pv_w32(KPV_AUD_BASE + 0x00, 1); /* open */
    pv_w32(KPV_AUD_BASE + 0x0C, k68_pv_buf_to_pa(le));
    pv_w32(KPV_AUD_BASE + 0x10, bytes);
    pv_w32(KPV_AUD_BASE + 0x00, 2); /* write_pcm */
    pv_w32(KPV_AUD_BASE + 0x00, 3); /* close */
    wb_free(le);
#else
    (void)pcm; (void)count; (void)rate;
#endif
}
