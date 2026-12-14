/* sha256.h - small bundled SHA-256 (FIPS 180-4), public domain style.
 * Bundled so the audit chain does not depend on the target libc offering a hash. */
#ifndef IG_SHA256_H
#define IG_SHA256_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  data[64];
    size_t   datalen;
} sha256_ctx_t;

void sha256_init(sha256_ctx_t *c);
void sha256_update(sha256_ctx_t *c, const void *data, size_t len);
void sha256_final(sha256_ctx_t *c, uint8_t out[32]);
/* One-shot helper: writes 64 lowercase hex chars plus NUL into hex[65]. */
void sha256_hex(const void *data, size_t len, char hex[65]);

#endif
