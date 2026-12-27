#include "wpa2.h"
#ifndef WPA2_HOST_TEST
#include "ukernel.h"
#define WPA2_LOG(...) kprintf(__VA_ARGS__)
#define WPA2_MEMCPY   kmemcpy
#define WPA2_MEMSET   kmemset
#define WPA2_STRLEN   kstrlen
#else
#include <string.h>
#include <stdio.h>
#define WPA2_LOG(...) do { printf(__VA_ARGS__); } while (0)
#define WPA2_MEMCPY   memcpy
#define WPA2_MEMSET   memset
#define WPA2_STRLEN   strlen
#endif

/* Clean-room IEEE 802.11i WPA / WPA2 Security Engine.
 * Strictly C11 / MSVC-compatible (zero VLAs, zero GNU attributes). */

static uint32_t w_rotl32(uint32_t x, uint32_t n) {
    return (x << n) | (x >> (32U - n));
}

static uint32_t w_rd32be(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |  (uint32_t)p[3];
}

static void w_wr32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v & 0xFFU);
}

static int w_ct_eq(const uint8_t *a, const uint8_t *b, size_t n) {
    uint8_t diff = 0U;
    for (size_t i = 0; i < n; i++) diff |= (uint8_t)(a[i] ^ b[i]);
    return diff == 0U;
}

/* ==================== SHA-1 (FIPS 180-4) ==================== */
typedef struct {
    uint32_t h[5];
    uint64_t bits;
    uint8_t  buf[64];
    size_t   pos;
} sha1_ctx_t;

static void sha1_block(sha1_ctx_t *s, const uint8_t blk[64]) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++) w[i] = w_rd32be(blk + i * 4);
    for (int i = 16; i < 80; i++) w[i] = w_rotl32(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);

    uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20)      { f = (b & c) | ((~b) & d);           k = 0x5A827999U; }
        else if (i < 40) { f = b ^ c ^ d;                      k = 0x6ED9EBA1U; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d);    k = 0x8F1BBCDCU; }
        else             { f = b ^ c ^ d;                      k = 0xCA62C1D6U; }
        uint32_t t = w_rotl32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = w_rotl32(b, 30); b = a; a = t;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}

static void sha1_init(sha1_ctx_t *s) {
    s->h[0] = 0x67452301U; s->h[1] = 0xEFCDAB89U;
    s->h[2] = 0x98BADCFEU; s->h[3] = 0x10325476U;
    s->h[4] = 0xC3D2E1F0U;
    s->bits = 0; s->pos = 0;
}

static void sha1_update(sha1_ctx_t *s, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        s->buf[s->pos++] = data[i];
        s->bits += 8ULL;
        if (s->pos == 64) { sha1_block(s, s->buf); s->pos = 0; }
    }
}

static void sha1_final(sha1_ctx_t *s, uint8_t out[20]) {
    uint64_t total_bits = s->bits;
    s->buf[s->pos++] = 0x80U;
    if (s->pos > 56) {
        while (s->pos < 64) s->buf[s->pos++] = 0;
        sha1_block(s, s->buf);
        s->pos = 0;
    }
    while (s->pos < 56) s->buf[s->pos++] = 0;
    w_wr32be(s->buf + 56, (uint32_t)(total_bits >> 32));
    w_wr32be(s->buf + 60, (uint32_t)(total_bits & 0xFFFFFFFFU));
    sha1_block(s, s->buf);
    for (int i = 0; i < 5; i++) w_wr32be(out + i * 4, s->h[i]);
}

void wpa2_sha1(const uint8_t *data, size_t len, uint8_t out[20]) {
    sha1_ctx_t s;
    sha1_init(&s);
    if (len && data) sha1_update(&s, data, len);
    sha1_final(&s, out);
}

/* ==================== HMAC-SHA1 (RFC 2104) ==================== */
void wpa2_hmac_sha1(const uint8_t *key, size_t key_len,
                    const uint8_t *data, size_t data_len,
                    uint8_t out[20]) {
    uint8_t kblk[64], ipad[64], opad[64], inner[20];
    WPA2_MEMSET(kblk, 0, sizeof(kblk));
    if (key_len > 64) wpa2_sha1(key, key_len, kblk);
    else if (key_len && key) WPA2_MEMCPY(kblk, key, key_len);
    for (int i = 0; i < 64; i++) {
        ipad[i] = (uint8_t)(kblk[i] ^ 0x36U);
        opad[i] = (uint8_t)(kblk[i] ^ 0x5CU);
    }
    sha1_ctx_t s;
    sha1_init(&s);
    sha1_update(&s, ipad, 64);
    if (data_len && data) sha1_update(&s, data, data_len);
    sha1_final(&s, inner);

    sha1_init(&s);
    sha1_update(&s, opad, 64);
    sha1_update(&s, inner, 20);
    sha1_final(&s, out);
}

/* ==================== PBKDF2-HMAC-SHA1 (IEEE 802.11i) ==================== */
void wpa2_pbkdf2_sha1(const uint8_t *pass, size_t pass_len,
                      const uint8_t *salt, size_t salt_len,
                      uint32_t iterations, uint8_t *out, size_t out_len) {
    uint8_t salt_blk[128];
    if (salt_len > 124) salt_len = 124;
    if (salt_len && salt) WPA2_MEMCPY(salt_blk, salt, salt_len);

    uint32_t blk_idx = 1U;
    size_t pos = 0;
    while (pos < out_len) {
        w_wr32be(salt_blk + salt_len, blk_idx++);
        uint8_t u[20], t[20];
        wpa2_hmac_sha1(pass, pass_len, salt_blk, salt_len + 4, u);
        WPA2_MEMCPY(t, u, 20);
        for (uint32_t i = 1; i < iterations; i++) {
            uint8_t u_next[20];
            wpa2_hmac_sha1(pass, pass_len, u, 20, u_next);
            WPA2_MEMCPY(u, u_next, 20);
            for (int k = 0; k < 20; k++) t[k] ^= u[k];
        }
        size_t take = out_len - pos;
        if (take > 20) take = 20;
        WPA2_MEMCPY(out + pos, t, take);
        pos += take;
    }
}

void wpa2_derive_pmk(const char *passphrase, const char *ssid, uint8_t pmk[WPA2_PMK_LEN]) {
    size_t plen = passphrase ? WPA2_STRLEN(passphrase) : 0;
    size_t slen = ssid ? WPA2_STRLEN(ssid) : 0;
    wpa2_pbkdf2_sha1((const uint8_t *)passphrase, plen,
                     (const uint8_t *)ssid, slen, 4096U, pmk, WPA2_PMK_LEN);
}

/* ==================== PRF-512 Pairwise Key Expansion ==================== */
static int w_cmp6(const uint8_t a[6], const uint8_t b[6]) {
    for (int i = 0; i < 6; i++) { if (a[i] != b[i]) return (int)a[i] - (int)b[i]; }
    return 0;
}

static int w_cmp32(const uint8_t a[32], const uint8_t b[32]) {
    for (int i = 0; i < 32; i++) { if (a[i] != b[i]) return (int)a[i] - (int)b[i]; }
    return 0;
}

void wpa2_derive_ptk(const uint8_t pmk[WPA2_PMK_LEN],
                     const uint8_t aa[6], const uint8_t spa[6],
                     const uint8_t anonce[WPA2_NONCE_LEN],
                     const uint8_t snonce[WPA2_NONCE_LEN],
                     uint8_t ptk[WPA2_PTK_LEN]) {
    static const char label[] = "Pairwise key expansion";
    uint8_t msg[23 + 12 + 64 + 1];
    size_t off = 0;
    WPA2_MEMCPY(msg + off, label, 23); off += 23; /* includes trailing '\0' */
    if (w_cmp6(aa, spa) < 0) {
        WPA2_MEMCPY(msg + off, aa, 6); off += 6;
        WPA2_MEMCPY(msg + off, spa, 6); off += 6;
    } else {
        WPA2_MEMCPY(msg + off, spa, 6); off += 6;
        WPA2_MEMCPY(msg + off, aa, 6); off += 6;
    }
    if (w_cmp32(anonce, snonce) < 0) {
        WPA2_MEMCPY(msg + off, anonce, 32); off += 32;
        WPA2_MEMCPY(msg + off, snonce, 32); off += 32;
    } else {
        WPA2_MEMCPY(msg + off, snonce, 32); off += 32;
        WPA2_MEMCPY(msg + off, anonce, 32); off += 32;
    }

    uint8_t out[80];
    for (uint8_t i = 0; i < 4; i++) {
        msg[off] = i;
        wpa2_hmac_sha1(pmk, WPA2_PMK_LEN, msg, off + 1, out + (size_t)i * 20U);
    }
    WPA2_MEMCPY(ptk, out, WPA2_PTK_LEN);
}

/* ==================== AES-128 (FIPS 197) ==================== */
static const uint8_t g_aes_sbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

static const uint8_t g_aes_rcon[10] = { 0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1B,0x36 };

static uint8_t aes_xtime(uint8_t x) {
    return (uint8_t)((x << 1) ^ ((x & 0x80U) ? 0x1BU : 0x00U));
}

static void aes128_expand(const uint8_t key[16], uint8_t rk[176]) {
    WPA2_MEMCPY(rk, key, 16);
    for (int i = 16; i < 176; i += 4) {
        uint8_t t[4] = { rk[i-4], rk[i-3], rk[i-2], rk[i-1] };
        if ((i % 16) == 0) {
            uint8_t tmp = t[0];
            t[0] = (uint8_t)(g_aes_sbox[t[1]] ^ g_aes_rcon[(i / 16) - 1]);
            t[1] = g_aes_sbox[t[2]];
            t[2] = g_aes_sbox[t[3]];
            t[3] = g_aes_sbox[tmp];
        }
        for (int j = 0; j < 4; j++) rk[i + j] = (uint8_t)(rk[i - 16 + j] ^ t[j]);
    }
}

void wpa2_aes128_encrypt_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    uint8_t rk[176], s[16];
    aes128_expand(key, rk);
    for (int i = 0; i < 16; i++) s[i] = (uint8_t)(in[i] ^ rk[i]);
    for (int rnd = 1; rnd <= 10; rnd++) {
        for (int i = 0; i < 16; i++) s[i] = g_aes_sbox[s[i]];
        uint8_t t;
        t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
        t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
        t = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = s[3]; s[3] = t;
        if (rnd < 10) {
            for (int c = 0; c < 4; c++) {
                uint8_t *p = s + c * 4;
                uint8_t a = p[0], b = p[1], cc = p[2], d = p[3];
                uint8_t x = (uint8_t)(a ^ b ^ cc ^ d);
                p[0] ^= (uint8_t)(x ^ aes_xtime((uint8_t)(a ^ b)));
                p[1] ^= (uint8_t)(x ^ aes_xtime((uint8_t)(b ^ cc)));
                p[2] ^= (uint8_t)(x ^ aes_xtime((uint8_t)(cc ^ d)));
                p[3] ^= (uint8_t)(x ^ aes_xtime((uint8_t)(d ^ a)));
            }
        }
        for (int i = 0; i < 16; i++) s[i] ^= rk[rnd * 16 + i];
    }
    WPA2_MEMCPY(out, s, 16);
}

/* ==================== AES-128-CCMP (RFC 3610, L=2, M=8) ==================== */
static void ccmp_cbc_mac(const uint8_t tk[16], const uint8_t nonce[13],
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *pt, size_t pt_len, uint8_t mac[8]) {
    uint8_t b[16], x[16];
    WPA2_MEMSET(x, 0, 16);
    /* B_0: Flags = Adata(64) | ((M-2)/2 << 3) | (L-1) = ((aad_len>0)<<6) | (3<<3) | 1 */
    b[0] = (uint8_t)((aad_len ? 0x40U : 0x00U) | (3U << 3) | 1U);
    WPA2_MEMCPY(b + 1, nonce, 13);
    b[14] = (uint8_t)((pt_len >> 8) & 0xFFU);
    b[15] = (uint8_t)(pt_len & 0xFFU);
    wpa2_aes128_encrypt_block(tk, b, x);

    if (aad_len > 0 && aad) {
        size_t pos = 0;
        WPA2_MEMSET(b, 0, 16);
        b[0] = (uint8_t)((aad_len >> 8) & 0xFFU);
        b[1] = (uint8_t)(aad_len & 0xFFU);
        size_t take = (aad_len < 14) ? aad_len : 14;
        WPA2_MEMCPY(b + 2, aad, take);
        pos += take;
        for (int i = 0; i < 16; i++) x[i] ^= b[i];
        wpa2_aes128_encrypt_block(tk, x, x);
        while (pos < aad_len) {
            WPA2_MEMSET(b, 0, 16);
            take = aad_len - pos;
            if (take > 16) take = 16;
            WPA2_MEMCPY(b, aad + pos, take);
            pos += take;
            for (int i = 0; i < 16; i++) x[i] ^= b[i];
            wpa2_aes128_encrypt_block(tk, x, x);
        }
    }

    size_t pos = 0;
    while (pos < pt_len) {
        WPA2_MEMSET(b, 0, 16);
        size_t take = pt_len - pos;
        if (take > 16) take = 16;
        WPA2_MEMCPY(b, pt + pos, take);
        pos += take;
        for (int i = 0; i < 16; i++) x[i] ^= b[i];
        wpa2_aes128_encrypt_block(tk, x, x);
    }
    WPA2_MEMCPY(mac, x, 8);
}

static void ccmp_ctr_crypt(const uint8_t tk[16], const uint8_t nonce[13],
                           const uint8_t *in, size_t len, uint8_t *out, uint8_t s0[16]) {
    uint8_t ctr[16], stream[16];
    ctr[0] = 0x01U; /* L - 1 = 1 */
    WPA2_MEMCPY(ctr + 1, nonce, 13);
    ctr[14] = 0; ctr[15] = 0;
    wpa2_aes128_encrypt_block(tk, ctr, s0);

    size_t pos = 0;
    uint16_t blk = 1U;
    while (pos < len) {
        ctr[14] = (uint8_t)(blk >> 8);
        ctr[15] = (uint8_t)(blk & 0xFFU);
        blk++;
        wpa2_aes128_encrypt_block(tk, ctr, stream);
        size_t take = len - pos;
        if (take > 16) take = 16;
        for (size_t i = 0; i < take; i++) out[pos + i] = (uint8_t)(in[pos + i] ^ stream[i]);
        pos += take;
    }
}

int wpa2_ccmp_encrypt(const uint8_t tk[16], const uint8_t nonce[13],
                      const uint8_t *aad, size_t aad_len,
                      const uint8_t *pt, size_t pt_len,
                      uint8_t *ct, uint8_t mic[8]) {
    if (!tk || !nonce || !mic || (pt_len && (!pt || !ct))) return -1;
    uint8_t raw_mac[8], s0[16];
    ccmp_cbc_mac(tk, nonce, aad, aad_len, pt, pt_len, raw_mac);
    ccmp_ctr_crypt(tk, nonce, pt, pt_len, ct, s0);
    for (int i = 0; i < 8; i++) mic[i] = (uint8_t)(raw_mac[i] ^ s0[i]);
    return 0;
}

int wpa2_ccmp_decrypt(const uint8_t tk[16], const uint8_t nonce[13],
                      const uint8_t *aad, size_t aad_len,
                      const uint8_t *ct, size_t ct_len,
                      const uint8_t mic[8], uint8_t *pt) {
    if (!tk || !nonce || !mic || (ct_len && (!ct || !pt))) return -1;
    uint8_t s0[16], raw_mac[8], calc_mic[8];
    ccmp_ctr_crypt(tk, nonce, ct, ct_len, pt, s0);
    ccmp_cbc_mac(tk, nonce, aad, aad_len, pt, ct_len, raw_mac);
    for (int i = 0; i < 8; i++) calc_mic[i] = (uint8_t)(raw_mac[i] ^ s0[i]);
    if (!w_ct_eq(calc_mic, mic, 8)) {
        if (ct_len) WPA2_MEMSET(pt, 0, ct_len); /* never leak unauthenticated plaintext */
        return -2;
    }
    return 0;
}

/* ==================== EAPOL-Key 4-Way Handshake ==================== */
void wpa2_ctx_init(wpa2_ctx_t *ctx, const uint8_t aa[6], const uint8_t spa[6],
                   const uint8_t pmk[WPA2_PMK_LEN], const uint8_t snonce[WPA2_NONCE_LEN]) {
    WPA2_MEMSET(ctx, 0, sizeof(*ctx));
    WPA2_MEMCPY(ctx->aa, aa, 6);
    WPA2_MEMCPY(ctx->spa, spa, 6);
    WPA2_MEMCPY(ctx->pmk, pmk, WPA2_PMK_LEN);
    WPA2_MEMCPY(ctx->snonce, snonce, WPA2_NONCE_LEN);
    ctx->state = WPA2_STATE_WAIT_MSG1;
}

void wpa2_eapol_mic(const uint8_t kck[WPA2_KCK_LEN], const uint8_t *eapol, size_t len, uint8_t out_mic[WPA2_MIC_LEN]) {
    uint8_t hmac[20];
    wpa2_hmac_sha1(kck, WPA2_KCK_LEN, eapol, len, hmac);
    WPA2_MEMCPY(out_mic, hmac, WPA2_MIC_LEN); /* WPA2 RSN uses HMAC-SHA1-128 */
}

int wpa2_handle_msg1(wpa2_ctx_t *ctx, const uint8_t anonce[WPA2_NONCE_LEN], uint64_t replay,
                     uint8_t out_mic[WPA2_MIC_LEN], const uint8_t *eapol_msg2_zeroed, size_t msg2_len) {
    if (!ctx || ctx->state != WPA2_STATE_WAIT_MSG1) return -1;
    WPA2_MEMCPY(ctx->anonce, anonce, WPA2_NONCE_LEN);
    ctx->replay_counter = replay;
    wpa2_derive_ptk(ctx->pmk, ctx->aa, ctx->spa, ctx->anonce, ctx->snonce, ctx->ptk);
    wpa2_eapol_mic(ctx->ptk, eapol_msg2_zeroed, msg2_len, out_mic);
    ctx->state = WPA2_STATE_WAIT_MSG3;
    return 0;
}

int wpa2_handle_msg3(wpa2_ctx_t *ctx, uint64_t replay,
                     const uint8_t *eapol_msg3, size_t msg3_len,
                     const uint8_t msg3_mic[WPA2_MIC_LEN],
                     const uint8_t *eapol_msg4_zeroed, size_t msg4_len,
                     uint8_t out_msg4_mic[WPA2_MIC_LEN]) {
    if (!ctx || ctx->state != WPA2_STATE_WAIT_MSG3 || replay <= ctx->replay_counter) return -1;
    uint8_t expected[WPA2_MIC_LEN];
    wpa2_eapol_mic(ctx->ptk, eapol_msg3, msg3_len, expected);
    if (!w_ct_eq(expected, msg3_mic, WPA2_MIC_LEN)) {
        ctx->state = WPA2_STATE_FAILED;
        return -2;
    }
    ctx->replay_counter = replay;
    wpa2_eapol_mic(ctx->ptk, eapol_msg4_zeroed, msg4_len, out_msg4_mic);
    ctx->state = WPA2_STATE_ESTABLISHED;
    return 0;
}

/* ==================== Self-Test (FIPS / IEEE 802.11i Vectors) ==================== */
bool wpa2_selftest(void) {
    /* 1. SHA-1("abc") */
    static const uint8_t sha1_abc[20] = {
        0xa9,0x99,0x3e,0x36,0x47,0x06,0x81,0x6a,0xba,0x3e,
        0x25,0x71,0x78,0x50,0xc2,0x6c,0x9c,0xd0,0xd8,0x9d
    };
    uint8_t d[20];
    wpa2_sha1((const uint8_t *)"abc", 3, d);
    if (!w_ct_eq(d, sha1_abc, 20)) return false;

    /* 2. AES-128 FIPS 197 Appendix B */
    static const uint8_t aes_k[16]  = { 0x2b,0x7e,0x15,0x16,0x28,0xae,0xd2,0xa6,0xab,0xf7,0x15,0x88,0x09,0xcf,0x4f,0x3c };
    static const uint8_t aes_pt[16] = { 0x32,0x43,0xf6,0xa8,0x88,0x5a,0x30,0x8d,0x31,0x31,0x98,0xa2,0xe0,0x37,0x07,0x34 };
    static const uint8_t aes_ct[16] = { 0x39,0x25,0x84,0x1d,0x02,0xdc,0x09,0xfb,0xdc,0x11,0x85,0x97,0x19,0x6a,0x0b,0x32 };
    uint8_t out16[16];
    wpa2_aes128_encrypt_block(aes_k, aes_pt, out16);
    if (!w_ct_eq(out16, aes_ct, 16)) return false;

    /* 3. PBKDF2-HMAC-SHA1 RFC 6070 ("password", "salt", 1) */
    static const uint8_t pb_exp[20] = {
        0x0c,0x60,0xc8,0x0f,0x96,0x1f,0x0e,0x71,0xf3,0xa9,
        0xb5,0x24,0xaf,0x60,0x12,0x06,0x2f,0xe0,0x37,0xa6
    };
    wpa2_pbkdf2_sha1((const uint8_t *)"password", 8, (const uint8_t *)"salt", 4, 1U, d, 20);
    if (!w_ct_eq(d, pb_exp, 20)) return false;

    /* 4. AES-128-CCMP encrypt/decrypt + tamper reject */
    static const uint8_t nonce[13] = { 0,1,2,3,4,5,6,7,8,9,10,11,12 };
    static const uint8_t aad[22]   = "AiXBench-80211i-Header";
    static const uint8_t msg[]     = "Hello WPA2-CCMP secure frame!";
    uint8_t ct[64], pt[64], mic[8];
    if (wpa2_ccmp_encrypt(aes_k, nonce, aad, 22, msg, sizeof(msg), ct, mic) != 0) return false;
    if (wpa2_ccmp_decrypt(aes_k, nonce, aad, 22, ct, sizeof(msg), mic, pt) != 0) return false;
    if (!w_ct_eq(pt, msg, sizeof(msg))) return false;
    ct[0] ^= 0x01U;
    if (wpa2_ccmp_decrypt(aes_k, nonce, aad, 22, ct, sizeof(msg), mic, pt) != -2) return false;

    /* 5. EAPOL-Key 4-Way Handshake state machine */
    uint8_t aa[6] = { 0xAA,0xBB,0xCC,0x01,0x02,0x03 }, spa[6] = { 0x11,0x22,0x33,0x04,0x05,0x06 };
    uint8_t pmk[32], an[32], sn[32], m2mic[16], m3mic[16], m4mic[16];
    uint8_t eap[32];
    WPA2_MEMSET(pmk, 0x42, 32); WPA2_MEMSET(an, 0x12, 32); WPA2_MEMSET(sn, 0x34, 32);
    WPA2_MEMSET(eap, 0x00, sizeof(eap));
    wpa2_ctx_t ctx;
    wpa2_ctx_init(&ctx, aa, spa, pmk, sn);
    if (wpa2_handle_msg1(&ctx, an, 1ULL, m2mic, eap, sizeof(eap)) != 0) return false;
    wpa2_eapol_mic(ctx.ptk, eap, sizeof(eap), m3mic);
    if (wpa2_handle_msg3(&ctx, 2ULL, eap, sizeof(eap), m3mic, eap, sizeof(eap), m4mic) != 0) return false;
    if (ctx.state != WPA2_STATE_ESTABLISHED) return false;
    return true;
}

void wpa2_driver_init(void) {
    bool ok = wpa2_selftest();
    WPA2_LOG("[WPA2] IEEE 802.11i self-test %s (SHA1/PBKDF2/PRF512/AES-128-CCMP/4-Way; RF requires Wi-Fi fw).\n",
             ok ? "OK" : "FAIL");
}
