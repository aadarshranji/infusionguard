/* ig_common.c - portable POSIX helpers used on both QNX and Linux.
 * clock_gettime(CLOCK_MONOTONIC): https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/clock_gettime.html
 * pthread_setschedparam:          https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/p/pthread_setschedparam.html */
#define _POSIX_C_SOURCE 200809L
#include "ig_os.h"
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

uint64_t ig_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

int ig_set_priority(int prio)
{
    struct sched_param sp;
    sp.sched_priority = prio;
#ifndef __QNX__
    /* Linux real-time priorities are 1..99 and need privileges; scale QNX-style values. */
    sp.sched_priority = prio > 99 ? 99 : prio;
#endif
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0 ? 0 : -1;
}

int ig_get_priority(void)
{
    struct sched_param sp;
    int policy;
    if (pthread_getschedparam(pthread_self(), &policy, &sp) != 0) return -1;
    return sp.sched_priority;
}

const char *ig_run_dir(void)
{
    static char dir[256];
    if (!dir[0]) {
        const char *e = getenv("IG_RUN_DIR");
        snprintf(dir, sizeof dir, "%s", (e && *e) ? e : "/tmp/infusionguard");
        mkdir(dir, 0777);
    }
    return dir;
}

int ig_write_pidfile(const char *prog)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s.pid", ig_run_dir(), prog);
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "%d\n", (int)getpid());
    fclose(f);
    return 0;
}

int ig_read_pidfile(const char *prog)
{
    char path[512];
    int pid = -1;
    snprintf(path, sizeof path, "%s/%s.pid", ig_run_dir(), prog);
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    if (fscanf(f, "%d", &pid) != 1) pid = -1;
    fclose(f);
    return pid;
}

void ig_sleep_ms(unsigned ms)
{
    struct timespec ts = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000L };
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {}
}
