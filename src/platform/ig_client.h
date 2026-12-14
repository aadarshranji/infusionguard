/* ig_client.h - small helpers every InfusionGuard process uses to reach auditd,
 * alarmd and safetyd, plus the operator actions shared by faultctl and ui_tcp. */
#ifndef IG_CLIENT_H
#define IG_CLIENT_H
#include <stdint.h>
#include "ig_proto.h"

/* Send one audit event (blocks until auditd has written and hashed it).
 * Returns the sequence number, or 0 if auditd is not reachable. */
uint64_t ig_audit(const char *src, const char *type, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
int ig_alarm(int msg_type, int alarm_id);                  /* RAISE/CLEAR/ACK */
int ig_alarm_query(ig_alarm_reply_t *out);
int ig_safety_query(ig_safety_reply_t *out);
int ig_safety_rearm(void);

/* Operator actions: "occlusion" "air" "stuck" "runaway" "slip" "hang" "resume"
 * "reset" "ack". who = name for the audit log. Returns 0 on success.
 * msg (optional) receives a one-line human summary. */
int ig_action(const char *who, const char *action, char *msg, int cap);
const char *ig_action_list(void);

#endif
