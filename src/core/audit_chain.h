/* audit_chain.h - tamper-evident, hash-chained JSON-lines audit log (pure C).
 *
 * Each line is:
 *   {"seq":N,"t_ms":T,"src":"safetyd","type":"ESTOP","msg":"...","prev":"<64 hex>","hash":"<64 hex>"}
 * where hash = SHA-256 of everything before ,"hash": (the "body"), and prev is
 * the hash of the previous line (64 zeros for the first). Editing, deleting or
 * reordering any line breaks the chain and audit_verify_* reports where.
 * Truncating the tail is only detectable against an external anchor (auditd
 * writes the head hash to slog2 as that anchor).
 */
#ifndef IG_AUDIT_CHAIN_H
#define IG_AUDIT_CHAIN_H
#include <stddef.h>
#include <stdint.h>

#define AUDIT_LINE_MAX 640
#define AUDIT_GENESIS "0000000000000000000000000000000000000000000000000000000000000000"

typedef struct {
    uint64_t next_seq;
    char     prev[65];
} audit_chain_t;

typedef struct {
    uint64_t lines_ok;
    uint64_t bad_line;      /* 1-based line number of first problem, 0 if none */
    char     reason[96];
    char     head[65];      /* hash of the last good line */
} audit_verify_t;

void audit_chain_init(audit_chain_t *c);
/* Build one line (with trailing '\n') and advance the chain. Returns length or -1. */
int  audit_chain_append(audit_chain_t *c, uint64_t t_ms, const char *src, const char *type,
                        const char *msg, char *out, size_t cap);

/* Streaming verify: call verify_begin, then verify_line for each line (without or
 * with trailing newline). Returns 0 if the line is good, -1 at the first failure
 * (later calls keep returning -1). */
void audit_verify_begin(audit_verify_t *v, audit_chain_t *c);
int  audit_verify_line(audit_verify_t *v, audit_chain_t *c, const char *line);
/* Convenience: verify a whole NUL-terminated buffer of lines. Returns 0 if intact. */
int  audit_verify_buffer(const char *buf, audit_verify_t *v);

#endif
