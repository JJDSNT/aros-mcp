/* oca_front - the bridge for an AROS program with a window (mcpattach, or the OpenCode app with
 * patches/): starts the bridge on a process of its own and hands its events to the program's task
 * through a bounded ring and one signal. The program's task never waits on the network: it Waits
 * on oca_front_mask() with its own signals, drains events with oca_front_take(), and posts commands
 * (cancel, drop), which only set a flag and wake the bridge.
 *
 *   f = oca_front_start(&cfg, "T:mcpattach.log", &why);     in the program's task
 *   Wait(own | oca_front_mask(f));  while (oca_front_take(f, &e)) show(&e);
 *   if (!oca_front_running(f)) ...                          the bridge ended (quit, max_connects)
 *   oca_front_stop(f);                                      quit, wait for the process, free
 *
 * The strings of cfg are copied (native_ca too). The event log (JSON lines) is optional. AROS only.
 * Benches: a non-NULL cfg.test_gate (any function) makes each worker wait at the bridge's gates
 * (OCA_GATE_*), noted as "gate handed|armed slot N", until oca_front_release(), at most 60 s. */
#ifndef OCA_FRONT_H
#define OCA_FRONT_H
#include "oca_bridge.h"
#include <exec/types.h>

#define OCA_FRONT_LINE 200

typedef struct {
    int kind;                       /* OCA_EV_* */
    int slot, outcome, effect, delivered, occupied;
    unsigned gen;
    char text[OCA_FRONT_LINE];      /* one line for a window */
} oca_front_ev;

typedef struct oca_front oca_front;

oca_front *oca_front_start(const oca_cfg *cfg, const char *log, const char **why);
ULONG oca_front_mask(oca_front *f);
int oca_front_take(oca_front *f, oca_front_ev *e);  /* 1 an event, 0 none */
int oca_front_running(oca_front *f);
int oca_front_lost(oca_front *f);                   /* events dropped because the ring was full */
int oca_front_cancel(oca_front *f, int slot);
int oca_front_drop(oca_front *f);
void oca_front_quit(oca_front *f);
void oca_front_release(oca_front *f);              /* benches: let a worker held at a gate go on */                 /* ask it to end; oca_front_running turns 0 */
void oca_front_log(oca_front *f, const char *line); /* a line of the program's own in the log */
const oca_bridge *oca_front_bridge(oca_front *f);   /* counters; read after it stopped, or roughly */
void oca_front_stop(oca_front *f);
#endif
