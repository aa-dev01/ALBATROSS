/* Included only by the single-vCPU QEMU profile build. Each transition
 * charges the previous bin. Never subtract CPU readings across threads. */
#pragma once

enum AlbBin {
    ALB_OTHER, ALB_TCG, ALB_SETUP, ALB_ACCESS, ALB_COMPLETE,
    ALB_TIMER, ALB_SYNC, ALB_BINS
};

enum AlbBin alb_enter(enum AlbBin next);
void alb_leave(enum AlbBin previous);
void alb_report(void);
