/* audit_chain.c - see audit_chain.h */
#include "audit_chain.h"
#include "sha256.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void audit_chain_init(audit_chain_t *c)
{
    c->next_seq = 1;
    memcpy(c->prev, AUDIT_GENESIS, 65);
}

/* JSON string escape for the small set of characters we may see. */
static size_t esc(const char *in, char *out, size_t cap)
{
    size_t n = 0;
    for (; in && *in && n + 7 < cap; in++) {
        unsigned char ch = (unsigned char)*in;
        if (ch == '"' || ch == '\\') { out[n++] = '\\'; out[n++] = (char)ch; }
        else if (ch == '\n') { out[n++] = '\\'; out[n++] = 'n'; }
        else if (ch < 0x20) { n += (size_t)snprintf(out + n, cap - n, "\\u%04x", ch); }
        else out[n++] = (char)ch;
    }
    out[n] = '\0';
    return n;
}

int audit_chain_append(audit_chain_t *c, uint64_t t_ms, const char *src, const char *type,
                       const char *msg, char *out, size_t cap)
{
    char es[64], et[64], em[320], body[AUDIT_LINE_MAX], hash[65];
    esc(src, es, sizeof es);
    esc(type, et, sizeof et);
    esc(msg, em, sizeof em);
    int n = snprintf(body, sizeof body,
        "{\"seq\":%" PRIu64 ",\"t_ms\":%" PRIu64 ",\"src\":\"%s\",\"type\":\"%s\",\"msg\":\"%s\",\"prev\":\"%s\"",
        c->next_seq, t_ms, es, et, em, c->prev);
    if (n < 0 || (size_t)n >= sizeof body) return -1;
    sha256_hex(body, (size_t)n, hash);
    int m = snprintf(out, cap, "%s,\"hash\":\"%s\"}\n", body, hash);
    if (m < 0 || (size_t)m >= cap) return -1;
    memcpy(c->prev, hash, 65);
    c->next_seq++;
    return m;
}

void audit_verify_begin(audit_verify_t *v, audit_chain_t *c)
{
    memset(v, 0, sizeof *v);
    audit_chain_init(c);
    memcpy(v->head, AUDIT_GENESIS, 65);
}

static int fail(audit_verify_t *v, const char *why)
{
    v->bad_line = v->lines_ok + 1;
    snprintf(v->reason, sizeof v->reason, "%s", why);
    return -1;
}

int audit_verify_line(audit_verify_t *v, audit_chain_t *c, const char *line)
{
    if (v->bad_line) return -1;
    size_t len = strlen(line);
    while (len && (line[len-1] == '\n' || line[len-1] == '\r')) len--;
    if (len == 0) return 0;                          /* tolerate blank lines */
    if (len >= AUDIT_LINE_MAX) return fail(v, "line too long");

    char buf[AUDIT_LINE_MAX];
    memcpy(buf, line, len);
    buf[len] = '\0';

    /* Split body and hash at the LAST ,"hash":" */
    const char *key = ",\"hash\":\"";
    char *h = NULL, *p = buf;
    while ((p = strstr(p, key)) != NULL) { h = p; p++; }
    if (!h) return fail(v, "missing hash field");
    char *hv = h + strlen(key);
    if (strlen(hv) != 66 || hv[64] != '"' || hv[65] != '}') return fail(v, "malformed hash field");
    hv[64] = '\0';

    size_t body_len = (size_t)(h - buf);
    char calc[65];
    sha256_hex(buf, body_len, calc);
    if (strcmp(calc, hv) != 0) return fail(v, "hash mismatch (line content was changed)");

    *h = '\0';  /* now buf holds only the body */
    char *pv = strstr(buf, ",\"prev\":\"");
    if (!pv || strlen(pv + 9) != 65) return fail(v, "malformed prev field");
    if (strncmp(pv + 9, c->prev, 64) != 0) return fail(v, "prev does not match previous hash (line removed or reordered)");

    if (strncmp(buf, "{\"seq\":", 7) != 0) return fail(v, "missing seq");
    uint64_t seq = strtoull(buf + 7, NULL, 10);
    if (seq != c->next_seq) return fail(v, "sequence gap");

    memcpy(c->prev, hv, 65);
    c->next_seq++;
    v->lines_ok++;
    memcpy(v->head, hv, 65);
    return 0;
}

int audit_verify_buffer(const char *buf, audit_verify_t *v)
{
    audit_chain_t c;
    audit_verify_begin(v, &c);
    const char *p = buf;
    char line[AUDIT_LINE_MAX + 2];
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n > AUDIT_LINE_MAX) { v->bad_line = v->lines_ok + 1; snprintf(v->reason, sizeof v->reason, "line too long"); return -1; }
        memcpy(line, p, n);
        line[n] = '\0';
        if (audit_verify_line(v, &c, line) != 0) return -1;
        p = e ? e + 1 : p + n;
    }
    return 0;
}
