/* Built into remote-port.c. The first translated run opens the interval.
 * A terminal sync can exit inside a timer or timer restart. */
#include "dispatch.h"

struct AlbStamp {
    int64_t wall, cpu;
};

static const char *const alb_names[ALB_BINS] = {
    "unassigned", "tcg", "setup", "access", "completion", "timer", "sync"
};
static struct AlbStamp alb_first, alb_last, alb_bins[ALB_BINS];
static uint64_t alb_calls[ALB_BINS];
static uint64_t alb_exits;
static enum AlbBin alb_active = ALB_OTHER;
static pthread_t alb_owner;
static bool alb_started;

static int64_t alb_time(clockid_t id)
{
    struct timespec ts;
    if (clock_gettime(id, &ts)) {
        abort();
    }
    return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}

static enum AlbBin alb_switch(enum AlbBin next)
{
    enum AlbBin previous = alb_active;
    struct AlbStamp now;
    now.wall = alb_time(CLOCK_MONOTONIC);
    now.cpu = alb_time(CLOCK_THREAD_CPUTIME_ID);
    if (!alb_started) {
        if (next != ALB_TCG) {
            abort();
        }
        alb_owner = pthread_self();
        alb_first = now;
        alb_started = true;
    } else {
        if (!pthread_equal(alb_owner, pthread_self())) {
            fprintf(stderr, "Dispatch changed thread\n");
            abort();
        }
        alb_bins[previous].wall += now.wall - alb_last.wall;
        alb_bins[previous].cpu += now.cpu - alb_last.cpu;
    }
    alb_active = next;
    alb_last = now;
    return previous;
}

enum AlbBin alb_enter(enum AlbBin next)
{
    alb_calls[next]++;
    return alb_switch(next);
}

void alb_leave(enum AlbBin previous)
{
    if (alb_active == ALB_TCG) {
        alb_exits++;
    }
    alb_switch(previous);
}

void alb_report(void)
{
    int i;
    alb_switch(ALB_OTHER);
    fprintf(stderr, "DISPATCH total wall=%" PRId64 " cpu=%" PRId64 "\n",
            alb_last.wall - alb_first.wall, alb_last.cpu - alb_first.cpu);
    fprintf(stderr, "DISPATCH tcg_returns=%" PRIu64 "\n", alb_exits);
    for (i = 0; i < ALB_BINS; i++) {
        fprintf(stderr, "DISPATCH %s calls=%" PRIu64 " wall=%" PRId64
                " cpu=%" PRId64 "\n", alb_names[i], alb_calls[i],
                alb_bins[i].wall, alb_bins[i].cpu);
    }
}
