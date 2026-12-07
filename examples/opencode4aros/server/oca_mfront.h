/* oca_mfront - oca_multi for an AROS program with a window (the OpenCode app with patches/): runs
 * the multi bridge on a process of its own and hands its events to the program's task through a
 * bounded ring and one signal, as oca_front does for the single bridge. The program's task never
 * waits on the network: it Waits on oca_mfront_mask() with its own signals, drains events with
 * oca_mfront_take(), and posts commands (add, remove), which are copied and wake the bridge.
 *
 * The strings of cfg are copied; the engine's password is wiped at stop. A server's token, given
 * in oca_att_cfg, goes through oca_multi_add's copy into the hub and is wiped on the way. AROS
 * only. The event log (one line per event, no credential) is optional. */
#ifndef OCA_MFRONT_H
#define OCA_MFRONT_H
#include "oca_multi.h"
#include <exec/types.h>

#define OCA_MFRONT_LINE 200

typedef struct {
    int kind;                       /* OCA_EV_* or OCA_MEV_* */
    int index, state, slot, outcome, effect, delivered;
    char att[MCP_HUB_NAME];
    char text[OCA_MFRONT_LINE];
} oca_mfront_ev;

typedef struct oca_mfront oca_mfront;

oca_mfront *oca_mfront_start(const oca_multi_cfg *cfg, const char *log, const char **why);
ULONG oca_mfront_mask(oca_mfront *f);
int oca_mfront_take(oca_mfront *f, oca_mfront_ev *e);   /* 1 an event, 0 none */
int oca_mfront_running(oca_mfront *f);
int oca_mfront_up(oca_mfront *f);
int oca_mfront_lost(oca_mfront *f);
int oca_mfront_add(oca_mfront *f, const oca_att_cfg *a);  /* 0 queued */
int oca_mfront_remove(oca_mfront *f, const char *name);
void oca_mfront_log(oca_mfront *f, const char *line);
void oca_mfront_stop(oca_mfront *f);                     /* quit, wait for the process, free */
#endif
