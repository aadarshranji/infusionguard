/* STUB for syntax checking only. Real QNX struct sigevent has sigev_coid,
 * sigev_priority, sigev_code; glibc's does not, so this macro only evaluates
 * its arguments. */
#ifndef STUB_SYS_SIGINFO_H
#define STUB_SYS_SIGINFO_H
#include <signal.h>
#define SIGEV_PULSE_INIT(ev, coid, prio, code, val) \
    ((void)(ev), (void)(coid), (void)(prio), (void)(code), (void)(val))
#endif
