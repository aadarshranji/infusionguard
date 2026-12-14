/* test_audit_chain.c - SHA-256 vectors and tamper detection. */
#include "tinytest.h"
#include "../src/core/audit_chain.h"
#include "../src/core/sha256.h"
#include <stdlib.h>
#include <string.h>

int main(void)
{
    char hex[65];
    /* FIPS 180-2 / NIST known answer test vectors */
    sha256_hex("abc", 3, hex);
    CHECK(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    sha256_hex("", 0, hex);
    CHECK(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
    const char *v448 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    sha256_hex(v448, strlen(v448), hex);
    CHECK(strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0);
    /* one million 'a' (multi-block, streaming) */
    sha256_ctx_t sc; uint8_t dg[32]; char mil[1000];
    memset(mil, 'a', sizeof mil);
    sha256_init(&sc);
    for (int i = 0; i < 1000; i++) sha256_update(&sc, mil, sizeof mil);
    sha256_final(&sc, dg);
    CHECK(dg[0] == 0xcd && dg[1] == 0xc7 && dg[30] == 0x2c && dg[31] == 0xd0);

    /* build a 6-line log */
    audit_chain_t c; audit_chain_init(&c);
    char log[8192] = "", line[AUDIT_LINE_MAX];
    const char *types[] = { "START", "ARMED", "FAULT", "ESTOP", "ALARM", "ACK" };
    for (int i = 0; i < 6; i++) {
        int n = audit_chain_append(&c, 1000u + (unsigned)i, "safetyd", types[i],
                                   i == 3 ? "reason=OCCLUSION \"quoted\" reaction_ms=41.2" : "ok", line, sizeof line);
        CHECK(n > 0 && line[n-1] == '\n');
        strcat(log, line);
    }
    CHECK(c.next_seq == 7);
    CHECK(strstr(log, "\\\"quoted\\\"") != NULL);     /* JSON escaped */
    CHECK(strstr(log, "\"prev\":\"" AUDIT_GENESIS "\"") != NULL);

    audit_verify_t v;
    CHECK(audit_verify_buffer(log, &v) == 0);
    CHECK(v.lines_ok == 6 && v.bad_line == 0);
    CHECK(strcmp(v.head, c.prev) == 0);

    /* tamper 1: change one character in line 4's message */
    char t1[8192]; strcpy(t1, log);
    char *p = strstr(t1, "OCCLUSION"); p[0] = 'X';
    CHECK(audit_verify_buffer(t1, &v) == -1);
    CHECK(v.bad_line == 4 && strstr(v.reason, "hash mismatch") != NULL);

    /* tamper 2: change the message AND recompute that line's own hash.
     * The next line's prev no longer matches, so line 5 fails. */
    {
        char t2[8192]; strcpy(t2, log);
        char *l4 = t2; for (int i = 0; i < 3; i++) l4 = strchr(l4, '\n') + 1;
        char *l4end = strchr(l4, '\n');
        char body[AUDIT_LINE_MAX]; size_t blen;
        char *hpos = strstr(l4, ",\"hash\":\"");
        blen = (size_t)(hpos - l4);
        memcpy(body, l4, blen); body[blen] = 0;
        char *q = strstr(body, "OCCLUSION"); memcpy(q, "NOTHING!!", 9);
        char nh[65]; sha256_hex(body, blen, nh);
        char rebuilt[8192];
        size_t pre = (size_t)(l4 - t2);
        memcpy(rebuilt, t2, pre);
        int k = sprintf(rebuilt + pre, "%s,\"hash\":\"%s\"}", body, nh);
        strcpy(rebuilt + pre + (size_t)k, l4end);
        CHECK(audit_verify_buffer(rebuilt, &v) == -1);
        CHECK(v.bad_line == 5 && strstr(v.reason, "prev") != NULL);
    }

    /* tamper 3: delete line 2 */
    {
        char t3[8192]; strcpy(t3, log);
        char *l2 = strchr(t3, '\n') + 1, *l3 = strchr(l2, '\n') + 1;
        memmove(l2, l3, strlen(l3) + 1);
        CHECK(audit_verify_buffer(t3, &v) == -1);
        CHECK(v.bad_line == 2);
    }

    /* tamper 4: swap lines 5 and 6 */
    {
        char t4[8192]; strcpy(t4, log);
        char *l5 = t4; for (int i = 0; i < 4; i++) l5 = strchr(l5, '\n') + 1;
        char *l6 = strchr(l5, '\n') + 1;
        char a[AUDIT_LINE_MAX], b[AUDIT_LINE_MAX];
        size_t la = (size_t)(l6 - l5); memcpy(a, l5, la); a[la] = 0;
        strcpy(b, l6);
        sprintf(l5, "%s%s", b, a);
        CHECK(audit_verify_buffer(t4, &v) == -1);
        CHECK(v.bad_line == 5);
    }

    /* garbage line */
    CHECK(audit_verify_buffer("hello world\n", &v) == -1 && v.bad_line == 1);
    /* empty log is valid */
    CHECK(audit_verify_buffer("", &v) == 0 && v.lines_ok == 0);
    TT_DONE("test_audit_chain");
}
