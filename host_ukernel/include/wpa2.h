#ifndef AMIGAOS68K_WPA2_H
#define AMIGAOS68K_WPA2_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* Clean-room IEEE 802.11i WPA / WPA2 Security Engine.
 * Strictly C11 / MSVC-compatible (zero VLAs, zero GNU attributes).
 *
 * Implements:
 *   - SHA-1 (FIPS 180-4) & HMAC-SHA1 (RFC 2104)
 *   - PBKDF2-HMAC-SHA1 (4096 iterations -> 256-bit PMK)
 *   - PRF-512 Pairwise Key Expansion (PMK -> 64-byte PTK: KCK/KEK/TK)
 *   - AES-128 (FIPS 197) & AES-128-CCMP (RFC 3610 / IEEE 802.11i)
 *   - EAPOL-Key 4-Way Handshake state machine (RSN/WPA2-PSK)
 */

#define WPA2_PMK_LEN   32U
#define WPA2_PTK_LEN   64U
#define WPA2_KCK_LEN   16U
#define WPA2_KEK_LEN   16U
#define WPA2_TK_LEN    16U
#define WPA2_NONCE_LEN 32U
#define WPA2_MIC_LEN   16U
#define WPA2_CCMP_MIC  8U

typedef enum {
    WPA2_STATE_IDLE = 0,
    WPA2_STATE_PMK_READY,
    WPA2_STATE_WAIT_MSG1,
    WPA2_STATE_WAIT_MSG3,
    WPA2_STATE_ESTABLISHED,
    WPA2_STATE_FAILED
} wpa2_state_t;

typedef struct {
    wpa2_state_t state;
    uint8_t      aa[6];              /* Authenticator (AP) MAC */
    uint8_t      spa[6];             /* Supplicant (STA) MAC */
    uint8_t      anonce[WPA2_NONCE_LEN];
    uint8_t      snonce[WPA2_NONCE_LEN];
    uint8_t      pmk[WPA2_PMK_LEN];
    uint8_t      ptk[WPA2_PTK_LEN];  /* KCK[16] | KEK[16] | TK[16] | MIC[16] */
    uint64_t     replay_counter;
    uint64_t     pn_tx;
    uint64_t     pn_rx;
} wpa2_ctx_t;

/* Primitives */
void wpa2_sha1(const uint8_t *data, size_t len, uint8_t out[20]);
void wpa2_hmac_sha1(const uint8_t *key, size_t key_len,
                    const uint8_t *data, size_t data_len,
                    uint8_t out[20]);
void wpa2_pbkdf2_sha1(const uint8_t *pass, size_t pass_len,
                      const uint8_t *salt, size_t salt_len,
                      uint32_t iterations, uint8_t *out, size_t out_len);
void wpa2_derive_pmk(const char *passphrase, const char *ssid, uint8_t pmk[WPA2_PMK_LEN]);
void wpa2_derive_ptk(const uint8_t pmk[WPA2_PMK_LEN],
                     const uint8_t aa[6], const uint8_t spa[6],
                     const uint8_t anonce[WPA2_NONCE_LEN],
                     const uint8_t snonce[WPA2_NONCE_LEN],
                     uint8_t ptk[WPA2_PTK_LEN]);

void wpa2_aes128_encrypt_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);

/* AES-128-CCMP (RFC 3610, nonce_len=13, mic_len=8) */
int  wpa2_ccmp_encrypt(const uint8_t tk[16], const uint8_t nonce[13],
                       const uint8_t *aad, size_t aad_len,
                       const uint8_t *pt, size_t pt_len,
                       uint8_t *ct, uint8_t mic[8]);
int  wpa2_ccmp_decrypt(const uint8_t tk[16], const uint8_t nonce[13],
                       const uint8_t *aad, size_t aad_len,
                       const uint8_t *ct, size_t ct_len,
                       const uint8_t mic[8], uint8_t *pt);

/* 4-Way Handshake (Supplicant side) */
void wpa2_ctx_init(wpa2_ctx_t *ctx, const uint8_t aa[6], const uint8_t spa[6],
                   const uint8_t pmk[WPA2_PMK_LEN], const uint8_t snonce[WPA2_NONCE_LEN]);
void wpa2_eapol_mic(const uint8_t kck[WPA2_KCK_LEN], const uint8_t *eapol, size_t len, uint8_t out_mic[WPA2_MIC_LEN]);
int  wpa2_handle_msg1(wpa2_ctx_t *ctx, const uint8_t anonce[WPA2_NONCE_LEN], uint64_t replay,
                      uint8_t out_mic[WPA2_MIC_LEN], const uint8_t *eapol_msg2_zeroed, size_t msg2_len);
int  wpa2_handle_msg3(wpa2_ctx_t *ctx, uint64_t replay,
                      const uint8_t *eapol_msg3, size_t msg3_len,
                      const uint8_t msg3_mic[WPA2_MIC_LEN],
                      const uint8_t *eapol_msg4_zeroed, size_t msg4_len,
                      uint8_t out_msg4_mic[WPA2_MIC_LEN]);

/* Init & self-test against FIPS/IEEE 802.11i vectors */
bool wpa2_selftest(void);
void wpa2_driver_init(void);

#endif /* AMIGAOS68K_WPA2_H */
